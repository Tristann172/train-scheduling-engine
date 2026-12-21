#include "Calendar.h"
#include "FileManager.h"
#include "StationList.h"
#include "TrainList.h"

#include "StationNode.h"
#include "TrainNode.h"
#include "CarriageNode.h"
#include "StopScheduleNode.h"

#include <iostream>
#include <fstream>
#include <sstream>
#include <string>
#include <filesystem>

using namespace std;

namespace {
const char* maintenanceResourceName(int resourceType) {
    if (resourceType == 0) return "STATION";
    if (resourceType == 1) return "BLOCK";
    return resourceType == 3 ? "SERVICE" : "TRACK";
}

bool trainHeader(const string& line, string& code, int& direction) {
    const size_t separator = line.find('|');
    if (separator == string::npos) return false;
    code = line.substr(0, separator);
    if (code.empty() || code == "EPOCH" || code == "CARRIAGE" ||
        code == "STOP" || code == "MAINTENANCE") return false;
    const size_t end = line.find('|', separator + 1);
    string value = line.substr(separator + 1, end == string::npos ? end : end - separator - 1);
    if (!value.empty() && value.back() == '\r') value.pop_back();
    if (value != "0" && value != "1") return false;
    direction = value[0] - '0';
    return true;
}

// Tăng phần số mà không giới hạn số chữ số của mã trong dữ liệu cũ.
string nextTrainNumber(string code) {
    size_t i = code.size();
    while (i > 0 && code[i - 1] == '9') {
        code[i - 1] = '0';
        --i;
    }
    if (i > 0 && code[i - 1] >= '0' && code[i - 1] <= '8') ++code[i - 1];
    else code.insert(i, "1");
    return code;
}

bool readTextFile(const string& path, string& value) {
    ifstream in(path, ios::binary);
    if (!in) return false;
    ostringstream buffer;
    buffer << in.rdbuf();
    value = buffer.str();
    return !in.bad();
}

bool writeTextFile(const string& path, const string& value) {
    ofstream out(path, ios::binary | ios::trunc);
    if (!out) return false;
    out << value;
    out.close();
    return !out.fail();
}
}

bool FileManager::normalizeTrainCodes(const string& scheduleDirectory) {
    const string paths[2] = {scheduleDirectory + "/trains.txt",
                             scheduleDirectory + "/timetable_base.txt"};
    string original[2], updated[2];
    HashMap<string, bool, StringHash> reserved;
    HashMap<string, string, StringHash> aliases;
    for (int i = 0; i < 2; ++i) {
        if (!readTextFile(paths[i], original[i])) return false;
        istringstream lines(original[i]);
        string line, code;
        int direction;
        // Dành trước tất cả mã đang tồn tại ở hai tệp để không trùng tàu.
        while (getline(lines, line))
            if (trainHeader(line, code, direction)) reserved.insert(code, true);
    }
    for (int i = 0; i < 2; ++i) {
        istringstream lines(original[i]);
        string line, code;
        int direction;
        while (getline(lines, line)) {
            if (trainHeader(line, code, direction) &&
                Train::inferDirectionFromCode(code) != direction) {
                const string key = code + "|" + to_string(direction);
                string* alias = aliases.find(key);
                if (!alias) {
                    string candidate = code;
                    do {
                        candidate = nextTrainNumber(candidate);
                    } while (Train::inferDirectionFromCode(candidate) != direction ||
                             reserved.find(candidate));
                    aliases.insert(key, candidate);
                    reserved.insert(candidate, true);
                    alias = aliases.find(key);
                    cout << "Train code: " << code << " -> " << *alias << '\n';
                }
                line.replace(0, code.size(), *alias);
            }
            updated[i] += line;
            if (!lines.eof()) updated[i] += '\n';
        }
    }
    if (original[0] == updated[0] && original[1] == updated[1]) return true;

    // Sao lưu hai tệp gốc trước khi cập nhật đồng nhất cả lịch và tham chiếu.
    string backups[2];
    for (int i = 0; i < 2; ++i) {
        backups[i] = paths[i] + ".before-direction";
        int suffix = 1;
        while (filesystem::exists(backups[i]))
            backups[i] = paths[i] + ".before-direction-" + to_string(suffix++);
        error_code error;
        if (!filesystem::copy_file(paths[i], backups[i], error) || error) return false;
    }
    for (int i = 0; i < 2; ++i) {
        if (original[i] == updated[i]) continue;
        if (!writeTextFile(paths[i], updated[i])) {
            for (int j = 0; j <= i; ++j) {
                error_code error;
                filesystem::copy_file(backups[j], paths[j], filesystem::copy_options::overwrite_existing, error);
                if (error) cerr << "Restore backup manually: " << backups[j] << '\n';
            }
            return false;
        }
    }
    return true;
}

// ==================== STATIONS ====================
void FileManager::loadStations(const string& filename, StationList& stationList) {
    ifstream inFile(filename);
    if (!inFile.is_open()) return;

    string line;
    while (getline(inFile, line)) {
        if (line.empty()) continue;
        stringstream ss(line);
        string strID, name, strKm, strTracks;

        if (getline(ss, strID, '|') && getline(ss, name, '|') &&
            getline(ss, strKm, '|') && getline(ss, strTracks, '|')) {
            stationList.addStation(stoi(strID), name, stod(strKm), stoi(strTracks));
        }
    }
    inFile.close();
}

bool FileManager::saveStations(const string& filename, const StationList& stationList) {
    ofstream outFile(filename);
    if (!outFile.is_open()) return false;

    for (LinkedList<StationNode*>::Node* station = stationList.getHead();
         station != nullptr; station = station->next) {
        StationNode* st = station->data;
        outFile << st->getStationID() << "|"
                << st->getName() << "|"
                << st->getKmMarker() << "|"
                << st->getMaxTracks() << "\n";
    }
    outFile.close();
    return !outFile.fail();
}

// ==================== TRAINS ====================
void FileManager::loadTrains(const string& filename, TrainList& trainList) {
    ifstream inFile(filename);
    if (!inFile.is_open()) return;

    string line;
    TrainNode* currentTrain = nullptr;

    while (getline(inFile, line)) {
        if (line.empty()) continue;

        stringstream ss(line);
        string token;
        getline(ss, token, '|');

        if (token == "EPOCH") {
            string value;
            if (getline(ss, value)) Calendar::parseDate(value, Calendar::epochDay);
        } else if (token == "MAINTENANCE") {
            string resource;
            string strFirst;
            string strSecond;
            string strStart;
            string strEnd;
            if (getline(ss, resource, '|') && getline(ss, strFirst, '|') &&
                getline(ss, strSecond, '|') && getline(ss, strStart, '|') &&
                getline(ss, strEnd, '|')) {
                trainList.addMaintenance(resource, stoi(strFirst), stoi(strSecond),
                                          stoi(strStart), stoi(strEnd));
            }
        } else if (token == "CARRIAGE") {
            if (currentTrain) {
                string strNo, type;
                if (getline(ss, strNo, '|') && getline(ss, type, '|')) {
                    currentTrain->addCarriage(stoi(strNo), type);
                }
            }
        } 
        else if (token == "STOP") {
            if (currentTrain) {
                string strStID, strArr, strDep, strTrack;
                if (getline(ss, strStID, '|') && getline(ss, strArr, '|') &&
                    getline(ss, strDep, '|') && getline(ss, strTrack, '|')) {
                    auto* stop = currentTrain->addSchedule(stoi(strStID), stoi(strArr), stoi(strDep), stoi(strTrack));
                    string kind;
                    if (stop && getline(ss, kind, '|')) stop->pass = kind == "PASS";
                }
            }
        } 
        else {
            // Định dạng dòng đầu: Mã Tàu | Hướng chạy [ | Độ ưu tiên ]
            string trainCode = token;
            string strDir, strPrio;

            currentTrain = nullptr;
            if (getline(ss, strDir, '|')) {
                int prio = -1;
                if (getline(ss, strPrio, '|') && !strPrio.empty()) {
                    try {
                        prio = stoi(strPrio);
                    } catch (...) {
                        prio = -1;
                    }
                }

                if (!strDir.empty() && strDir.back() == '\r') strDir.pop_back();
                if ((strDir == "0" || strDir == "1") &&
                    trainList.addTrain(trainCode, strDir[0] - '0', prio)) {
                    currentTrain = trainList.findTrainByCode(trainCode);
                } else {
                    cerr << "Invalid or duplicate train code: " << trainCode << '\n';
                }
            }
        }
    }
    inFile.close();
}

bool FileManager::saveTrains(const string& filename, const TrainList& trainList) {
    ofstream outFile(filename);
    if (!outFile.is_open()) return false;

    outFile << "EPOCH|" << Calendar::date(Calendar::epochDay) << "\n";
    for (int i = 0; i < trainList.getMaintenanceCount(); ++i) {
        const MaintenanceWindow& window = trainList.getMaintenance(i);
        outFile << "MAINTENANCE|" << maintenanceResourceName(window.resourceType)
                << "|" << window.firstID
                << "|" << window.secondID
                << "|" << window.startMinute
                << "|" << window.endMinute << "\n";
    }

    for (LinkedList<TrainNode*>::Node* trainNode = trainList.getHead();
         trainNode != nullptr; trainNode = trainNode->next) {
        TrainNode* tr = trainNode->data;
        // Lưu kèm độ ưu tiên vào cột thứ 3: Mã Tàu | Hướng chạy | Độ ưu tiên
        outFile << tr->getTrainCode() << "|" 
                << tr->getDirection() << "|" 
                << tr->getPriority() << "\n";

        for (LinkedList<CarriageNode*>::Node* carriage = tr->getHeadCarriage();
             carriage != nullptr; carriage = carriage->next) {
            CarriageNode* c = carriage->data;
            outFile << "CARRIAGE|" << c->getCarriageNo() << "|" << c->getType() << "\n";
        }

        for (LinkedList<StopScheduleNode*>::Node* stop = tr->getHeadSchedule();
             stop != nullptr; stop = stop->next) {
            StopScheduleNode* s = stop->data;
            outFile << "STOP|" << s->getStationID() << "|" << s->plannedArrival << "|" << s->plannedDeparture
                    << "|" << s->plannedTrack << (s->pass ? "|PASS" : "") << "\n";
        }
    }
    outFile.close();
    return !outFile.fail();
}
