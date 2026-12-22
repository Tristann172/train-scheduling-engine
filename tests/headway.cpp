#include "FileManager.h"
#include "StationList.h"
#include "TrainList.h"
#include <algorithm>
#include <iostream>
#include <random>
#include <stdexcept>
#include <vector>

using namespace std;
#define CHECK(condition) do { if (!(condition)) throw runtime_error( \
    string("Line ") + to_string(__LINE__) + ": " #condition); } while (false)

struct Interval {
    int from, to, track, start, end;
};

// Independent pairwise check, including the train behind the immediate follower.
int verify(TrainList& trains, StationList& stations) {
    vector<Interval> intervals;
    int concurrent = 0;
    for (auto* row = trains.getHead(); row; row = row->next) {
        for (auto* n = row->data->getHeadSchedule(); n; n = n->next) {
            auto& s = *n->data;
            CHECK(s.departureMinute >= s.arrivalMinute);
            CHECK(s.trackUsed >= 1 && s.trackUsed <= stations.findStationByID(s.stationID)->maxTracks);
            intervals.push_back({s.stationID, s.stationID, s.trackUsed, s.arrivalMinute, s.departureMinute});
            if (!n->next) continue;
            auto& next = *n->next->data;
            CHECK(next.arrivalMinute - s.departureMinute == next.plannedArrival - s.plannedDeparture);
            intervals.push_back({s.stationID, next.stationID, 0, s.departureMinute, next.arrivalMinute});
        }
    }
    constexpr int h = TrainList::HEADWAY;
    constexpr int following = TrainList::FOLLOWING_HEADWAY;
    for (size_t i = 0; i < intervals.size(); ++i) {
        const auto& a = intervals[i];
        for (size_t j = i + 1; j < intervals.size(); ++j) {
            const auto& b = intervals[j];
            if (a.track != b.track || minmax(a.from, a.to) != minmax(b.from, b.to)) continue;
            if (a.track || a.from != b.from) {
                CHECK(a.end + h <= b.start || b.end + h <= a.start);
            } else {
                CHECK((a.start + following <= b.start && a.end + following <= b.end) ||
                      (b.start + following <= a.start && b.end + following <= a.end));
                if (a.start < b.end && b.start < a.end) ++concurrent;
            }
        }
        for (int j = 0; j < trains.getMaintenanceCount(); ++j) {
            const auto& w = trains.getMaintenance(j);
            bool matches = a.track
                ? w.firstID == a.from && (w.resourceType == 0 || (w.resourceType == 2 && w.secondID == a.track))
                : w.resourceType == 1 && w.firstID == min(a.from,a.to) && w.secondID == max(a.from,a.to);
            CHECK(!matches || a.end + h <= w.startMinute || w.endMinute <= a.start);
        }
    }
    return concurrent;
}

struct Scenario {
    StationList stations;
    TrainList trains;
    Scenario(int tracks = 5) {
        stations.addStation(1,"A",0,tracks);
        stations.addStation(2,"B",60,tracks);
    }
    Train* add(string code, int start, int end, int track = 1) {
        int dir = Train::inferDirectionFromCode(code);
        CHECK(trains.addTrain(code, dir));
        auto* t = trains.findTrainByCode(code);
        CHECK(t->addSchedule(dir ? 1 : 2,start,start,track));
        CHECK(t->addSchedule(dir ? 2 : 1,end,end,track));
        return t;
    }
    int run() {
        trains.resolveConflictAndScheduleSiding(&stations);
        return verify(trains, stations);
    }
};
int depart(Train* t) { return t->getHeadSchedule()->data->departureMinute; }
int arrive(Train* t) { return t->getTailSchedule()->data->arrivalMinute; }

int main() {
    {
        Scenario s;
        s.add("TN1",0,60);
        auto* faster = s.add("SE3",20,50,2);
        CHECK(s.run() == 1 && depart(faster) == 50 && arrive(faster) == 80);
        CHECK(s.trains.applyDelayAndReschedule("TN1",1,5,&s.stations));
        CHECK(depart(faster) == 55);
        verify(s.trains,s.stations);
    }
    {
        Scenario s;
        s.add("SE1", 0, 1);
        auto* follower = s.add("TN3", 11, 12, 2);
        CHECK(s.run() == 0);
        CHECK(depart(follower) == 20 && arrive(follower) == 21);
    }
    {
        Scenario s;
        auto* low = s.add("HH1",0,60,2);
        auto* high = s.add("SE3",0,60);
        auto* third = s.add("TN5",20,80,3);
        auto* reverse = s.add("HH2",30,90,4);
        CHECK(s.run() == 3);
        CHECK(depart(high) == 0 && depart(low) == 40 && depart(third) == 20);
        CHECK(depart(reverse) == 110);
    }
    {
        Scenario s;
        s.add("SE1",1410,1450);
        auto* b = s.add("TN3",1430,1470,2);
        CHECK(s.trains.addMaintenance("BLOCK",2,1,1460,1500));
        CHECK(s.run() == 0 && depart(b) == 1500);
        CHECK(s.trains.removeMaintenance("BLOCK",1,2,1460,1500));
        CHECK(s.run() == 1 && depart(b) == 1430);
    }
    {
        Scenario s(1);
        s.add("SE1",0,60);
        auto* t = s.add("TN3",10,70);
        CHECK(s.run() == 1 && depart(t) == 20);
        s.trains.addMaintenance("STATION",2,0,70,100);
        CHECK(s.run() == 1 && arrive(t) == 100);
    }
    {
        Scenario s;
        s.stations.addStation(3,"Mid",30,2);
        auto* direct = s.add("SE1",0,60);
        s.trains.addMaintenance("BLOCK",3,2,40,80);
        s.run();
        CHECK(depart(direct) == 50 && arrive(direct) == 110);
        CHECK(direct->schedule.getSize() == 2);
        s.trains.removeMaintenance("BLOCK",3,2,40,80);
        CHECK(s.trains.addTrain("HH2",0));
        auto* reverse = s.trains.findTrainByCode("HH2");
        reverse->addSchedule(2,40,40,2);
        reverse->addSchedule(3,70,70,2);
        s.run();
        CHECK(depart(reverse) == 70);
    }
    {
        Scenario s;
        s.add("TN1",0,60);
        s.add("TN3",15,75,2);
        auto* reverse = s.add("SE2",30,90,3);
        s.run();
        CHECK(depart(reverse) == 30);
        CHECK(depart(s.trains.findTrainByCode("TN1")) >= 100);
        CHECK(depart(s.trains.findTrainByCode("TN3")) >= 100);
    }
    {
        Scenario s;
        s.stations.clear();
        const string root = "data/schedules/full-route/";
        FileManager::loadStations(root + "stations.txt", s.stations);
        FileManager::loadTrains(root + "trains.txt", s.trains);
        CHECK(s.trains.getSize() == 4 && s.stations.getSize() == 18);
        CHECK(s.run() > 0);
        auto stop = [&](const string& code, int id) {
            auto* train = s.trains.findTrainByCode(code);
            CHECK(train && train->schedule.getSize() == 18);
            for (auto* n = train->getHeadSchedule(); n; n = n->next)
                if (n->data->stationID == id) return n->data;
            throw runtime_error("Missing demo stop");
        };
        CHECK(stop("SE1",108)->trackUsed == 2);
        CHECK(stop("SE1",102)->suspended && stop("SE1",102)->commercialMinutes == 5);
        CHECK(stop("SE1",103)->suspended && stop("SE1",103)->commercialMinutes == 0);
        CHECK(!stop("SE1",114)->suspended && stop("SE1",114)->commercialMinutes == 5);
        CHECK(stop("SE1",111)->pass && stop("SE1",111)->arrivalMinute == stop("SE1",111)->departureMinute);
        CHECK(stop("TN3",103)->pass && stop("TN3",103)->departureMinute > stop("TN3",103)->arrivalMinute);
        CHECK(stop("SE1",109)->waitNotes.find("Phong tỏa") != string::npos);
        CHECK(stop("TN4",118)->waitNotes.find("Giãn cách") != string::npos);
        CHECK(stop("SE2",112)->waitNotes.find("Nhường") != string::npos);
        CHECK(stop("SE2",112)->waitNotes.find("Bảo trì ray") != string::npos);
        CHECK(stop("TN3",110)->waitNotes.find("Nhường") != string::npos);
        CHECK(s.trains.removeMaintenance("SERVICE",102,0,585,605));
        s.run();
        CHECK(stop("SE1",102)->commercialMinutes == 10);
        CHECK(s.trains.applyDelayAndReschedule("SE1",101,20,&s.stations));
        verify(s.trains,s.stations);
        cout << "full-route: four trains, restrictions, reopening and delay passed" << endl;
    }
    for (const string folder : {"01-current", "02-headway", "03-maintenance"}) {
        Scenario s;
        s.stations.clear();
        const string root = "data/schedules/short/" + folder + "/";
        FileManager::loadStations(root + "stations.txt", s.stations);
        FileManager::loadTrains(root + "trains.txt", s.trains);
        CHECK(s.stations.getSize() == 18);
        CHECK(s.trains.getSize() == (folder == "02-headway" ? 3 : 4));
        for (auto* row = s.trains.getHead(); row; row = row->next)
            CHECK(row->data->schedule.getSize() == 18);
        CHECK(s.run() > 0);
        cout << "short/" << folder << " passed" << endl;
    }
    for (string folder : {"evaluation", "test", "previous"}) {
        Scenario s;
        s.stations.clear();
        string base = "data/schedules/" + folder + "/";
        FileManager::loadStations(base+"stations.txt",s.stations);
        FileManager::loadTrains(base+"trains.txt",s.trains);
        CHECK(s.trains.getSize() > 0);
        int shared = s.run(), late = 0;
        for (auto* n = s.trains.getHead(); n; n = n->next) {
            late += max(0, arrive(n->data) - n->data->getTailSchedule()->data->plannedArrival);
        }
        cout << folder << " concurrent pairs=" << shared << " late minutes=" << late << endl;
        if (folder != "evaluation") continue;
        CHECK(shared == 4 && late == 420);
        CHECK(arrive(s.trains.findTrainByCode("SE21")) == 760);
        CHECK(arrive(s.trains.findTrainByCode("SE25")) == 1240);
        CHECK(arrive(s.trains.findTrainByCode("HH22")) == 1585);
        CHECK(arrive(s.trains.findTrainByCode("SE23")) == 1935);
        CHECK(arrive(s.trains.findTrainByCode("TN27")) == 680);
        CHECK(arrive(s.trains.findTrainByCode("SE27")) == 960);
        CHECK(arrive(s.trains.findTrainByCode("TN25")) == 750);
        auto* tn = s.trains.findTrainByCode("TN21");
        CHECK(depart(tn) == 500 && arrive(tn) == 780);
        for (auto* n = tn->getHeadSchedule(); n; n = n->next)
            cout << n->data->stationID << " " << n->data->arrivalMinute << "-" << n->data->departureMinute
                 << " " << n->data->waitNotes << endl;
        CHECK(s.run() == shared && arrive(tn) == 780);
    }
    mt19937 rng(21);
    int fallback = 0;
    for (int i = 0; i < 200; ++i) {
        Scenario s(1 + rng()%4);
        for (int j = 1; j <= 8; ++j) {
            int start = rng()%100;
            s.add(string(j%3 == 0 ? "SE" : "TN") + to_string(j), start, start+15+rng()%80);
        }
        s.trains.addMaintenance("BLOCK",1,2,80,95);
        s.trains.addMaintenance("TRACK",2,1,130,150);
        s.run();
        if (s.trains.getLog(0).find("Không hội tụ") != string::npos) ++fallback;
    }
    CHECK(fallback == 0);
    for (int i = 0; i < 100; ++i) {
        Scenario s(2);
        s.stations.addStation(3,"C",100,1 + rng()%3);
        s.stations.addStation(4,"D",140,2);
        for (int j = 1; j <= 6; ++j) {
            string code = string(j%3 == 0 ? "SE" : "TN") + to_string(j);
            CHECK(s.trains.addTrain(code,j%2));
            auto* t = s.trains.findTrainByCode(code);
            int time = rng()%60;
            for (int k = 1; k <= 4; ++k) {
                int dwell = k == 1 || k == 4 ? 0 : rng()%15;
                CHECK(t->addSchedule(j%2 ? k : 5-k,time,time+dwell,1));
                time += dwell + 20 + rng()%40;
            }
        }
        s.trains.addMaintenance("BLOCK",2,3,80,95);
        s.trains.addMaintenance("STATION",3,0,130,150);
        s.trains.addMaintenance("SERVICE",2,0,65,135);
        s.run();
        if (s.trains.getLog(0).find("Không hội tụ") != string::npos) ++fallback;
    }
    cout << "300 random cases passed, serial fallback=" << fallback << endl;
    CHECK(fallback == 0);
}
