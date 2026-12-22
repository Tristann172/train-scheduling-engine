#include "TrainList.h" 
#include "StationList.h"
#include "StopScheduleNode.h"
#include "StationNode.h"
#include "MinHeap.h"
#include "HashMap.h"
#include <algorithm>
#include <iomanip>
#include <sstream>

using namespace std;

namespace {
    struct ScheduleEvent {
        int time;
        int endTime;
        int type; // 0: ga/ray, 1: khu gian
        int stationID;
        int targetStationID;
        int track;
        int sequence;
        TrainNode* train;
        StopScheduleNode* stop;

        ScheduleEvent()
            : time(0), endTime(0), type(0), stationID(0), targetStationID(0),
              track(0), sequence(0), train(nullptr), stop(nullptr) {}
    };

    struct ScheduleEventBefore {
        bool operator()(const ScheduleEvent& left, const ScheduleEvent& right) const {
            if (left.time != right.time) return left.time < right.time;
            if (left.train->getPriority() != right.train->getPriority()) {
                return left.train->getPriority() < right.train->getPriority();
            }
            return left.sequence < right.sequence;
        }
    };

    using EventQueue = MinHeap<ScheduleEvent, ScheduleEventBefore>;

    void pushTrainEvents(EventQueue& events, TrainNode* train, int& sequence, const StationList& stations) {
        for (auto* node = train->getHeadSchedule(); node; node = node->next) {
            auto* stop = node->data;
            ScheduleEvent event;
            event.train = train;
            event.stop = stop;
            event.stationID = stop->stationID;
            event.track = stop->trackUsed;
            event.time = stop->arrivalMinute;
            event.endTime = stop->departureMinute + TrainList::HEADWAY;
            event.sequence = sequence++;
            events.push(event);
            if (!node->next) continue;

            // Chuyến A → C có thể thiếu dòng PASS tại B. Nội suy theo km
            // để kiểm tra cả A–B, ray chính B và B–C mà không sửa lịch gốc.
            auto* from = stations.findStationByID(stop->stationID);
            auto* to = stations.findStationByID(node->next->data->stationID);
            event.time = stop->departureMinute;
            const int arrival = node->next->data->arrivalMinute;
            auto* left = from;
            while (true) {
                auto* right = to;
                if (left && to) {
                    for (auto* st = stations.getHead(); st; st = st->next) {
                        const double km = st->data->kmMarker;
                        if ((left->kmMarker < km && km < right->kmMarker) ||
                            (left->kmMarker > km && km > right->kmMarker)) right = st->data;
                    }
                }
                int exit = arrival;
                if (right != to) {
                    const double fraction = (right->kmMarker - from->kmMarker) /
                                            (to->kmMarker - from->kmMarker);
                    exit = stop->departureMinute + static_cast<int>(
                        fraction * (arrival - stop->departureMinute) + 0.5);
                }
                event.type = 1;
                event.targetStationID = right ? right->stationID : node->next->data->stationID;
                event.endTime = exit + TrainList::HEADWAY;
                event.sequence = sequence++;
                events.push(event);
                if (right == to) break;

                left = right;
                event.type = 0;
                event.time = exit;
                event.stationID = left->stationID;
                event.track = 1;
                event.sequence = sequence++;
                events.push(event);
            }
        }
    }

    // KHÓA TÀI NGUYÊN
    struct ResourceKey {
        int type; // 0: Ray trong ga, 1: Khu gian
        int id1;  
        int id2;  

        ResourceKey(int t = 0, int a = 0, int b = 0) {
            type = t;
            if (type == 1 && a > b) {
                id1 = b;
                id2 = a;
            } else {
                id1 = a;
                id2 = b;
            }
        }

        // Toán tử == để HashMap kiểm tra trùng lặp khóa
        bool operator==(const ResourceKey& other) const {
            return type == other.type && id1 == other.id1 && id2 == other.id2;
        }
    };

    // HÀM BĂM (Functor) DÀNH CHO KHÓA TÀI NGUYÊN
    struct ResourceKeyHash {
        unsigned long operator()(const ResourceKey& k) const {
            unsigned long hash = 2166136261UL;
            hash = (hash ^ static_cast<unsigned long>(k.type + 1)) * 16777619UL;
            hash = (hash ^ static_cast<unsigned long>(k.id1)) * 16777619UL;
            hash = (hash ^ static_cast<unsigned long>(k.id2)) * 16777619UL;
            return hash;
        }
    };

    // Hàm phụ trợ trích xuất Key từ sự kiện
    ResourceKey getEventKey(const ScheduleEvent& ev) {
        if (ev.type == 0) {
            return ResourceKey(0, ev.stationID, ev.track);
        }
        return ResourceKey(1, ev.stationID, ev.targetStationID);
    }
}

TrainList::TrainList()
    : trains(), trainsByCode(), structureRevision(0), logStart(0), logCount(0),
      maintenanceWindows(), maintenanceCount(0) {}

TrainList::~TrainList() {
    clear();
}

void TrainList::clear() {
    LinkedList<TrainNode*>::Node* train = trains.getHead();
    while (train) {
        delete train->data;
        train = train->next;
    }
    trains.clear();
    trainsByCode.clear();
    maintenanceCount = 0;
    ++structureRevision;
}

LinkedList<TrainNode*>::Node* TrainList::getHead() const {
    return trains.getHead();
}

bool TrainList::addTrain(const string& code, int direction, int priority) {
    if ((direction != 0 && direction != 1) || Train::inferDirectionFromCode(code) != direction ||
        priority < -1 || priority > 3 ||
        trainsByCode.find(code)) return false;
    TrainNode* newNode = Train::createTrain(code, direction, priority);
    trains.pushBack(newNode);
    trainsByCode.insert(code, newNode);
    ++structureRevision;
    return true;
}

TrainNode* TrainList::findTrainByCode(const string& code) const {
    TrainNode* const* train = trainsByCode.find(code);
    return train ? *train : nullptr;
}

bool TrainList::updateTrain(const string& code, int direction, int priority,
                            const StationList* stationList) {
    TrainNode* train = findTrainByCode(code);
    if (!train || !stationList || (direction != 0 && direction != 1) ||
        Train::inferDirectionFromCode(code) != direction ||
        priority < -1 || priority > 3) {
        return false;
    }
    // Chỉ đổi hướng khi thứ tự các ga hiện tại vẫn hợp lệ theo mốc km.
    StopScheduleNode* previous = nullptr;
    for (LinkedList<StopScheduleNode*>::Node* stopNode = train->getHeadSchedule();
         stopNode; stopNode = stopNode->next) {
        StopScheduleNode* current = stopNode->data;
        StationNode* currentStation = stationList->findStationByID(current->getStationID());
        StationNode* previousStation = previous
            ? stationList->findStationByID(previous->getStationID()) : nullptr;
        if (!currentStation || (previous &&
            (!previousStation ||
             (direction == 1
                ? currentStation->getKmMarker() <= previousStation->getKmMarker()
                : currentStation->getKmMarker() >= previousStation->getKmMarker())))) {
            return false;
        }
        previous = current;
    }
    const int resolvedPriority = priority > 0
        ? priority : TrainNode::inferPriorityFromCode(code);
    if (resolvedPriority != train->getDefaultPriority()) {
        LinkedList<TrainNode*>::Node* trainNode = trains.getHead();
        while (trainNode && trainNode->data != train) trainNode = trainNode->next;
        if (!trainNode) return false;

        TrainNode* replacement = Train::createTrain(code, direction, resolvedPriority);
        replacement->replaceOperationalDataFrom(*train);
        replacement->bumpScheduleRevision();
        trainNode->data = replacement;
        trainsByCode.insert(code, replacement);
        delete train;
        train = replacement;
    } else {
        train->setDirection(direction);
        train->setPriority(resolvedPriority);
        train->bumpScheduleRevision();
    }
    ++structureRevision;
    return true;
}

bool TrainList::removeTrain(const string& code) {
    TrainNode* train = findTrainByCode(code);
    if (!train) return false;
    LinkedList<TrainNode*>::Node* node = trains.getHead();
    while (node && node->data != train) node = node->next;
    if (!node || !trains.removeNode(node)) return false;
    trainsByCode.remove(code);
    delete train;
    ++structureRevision;
    return true;
}

bool TrainList::addCarriageToTrain(const string& code, int carriageNo,
                                   const string& type) {
    TrainNode* train = findTrainByCode(code);
    if (!train || !train->addCarriage(carriageNo, type)) return false;
    ++structureRevision;
    return true;
}

bool TrainList::updateCarriage(const string& code, int carriageNo,
                               const string& type) {
    TrainNode* train = findTrainByCode(code);
    CarriageNode* carriage = train ? train->findCarriage(carriageNo) : nullptr;
    if (!carriage || type.empty()) return false;
    carriage->setType(type);
    ++structureRevision;
    return true;
}

bool TrainList::removeCarriage(const string& code, int carriageNo) {
    TrainNode* train = findTrainByCode(code);
    if (!train) return false;
    LinkedList<CarriageNode*>::Node* node = train->getHeadCarriage();
    while (node && node->data->getCarriageNo() != carriageNo) node = node->next;
    if (!node) return false;
    delete node->data;
    train->carriages.removeNode(node);
    ++structureRevision;
    return true;
}

bool TrainList::addStopScheduleToTrain(const string& code, int stationID,
                                       int arrival, int departure, int track,
                                       StationList* stationList) {
    TrainNode* train = findTrainByCode(code);
    StationNode* station = stationList ? stationList->findStationByID(stationID) : nullptr;
    LinkedList<StopScheduleNode*>::Node* tailNode =
        train ? train->getTailSchedule() : nullptr;
    StopScheduleNode* tail = tailNode ? tailNode->data : nullptr;
    StationNode* previousStation = tail && stationList
        ? stationList->findStationByID(tail->getStationID()) : nullptr;
    if (!train || !station || track > station->getMaxTracks() ||
        (tail && (arrival < tail->plannedDeparture || !previousStation ||
            (train->getDirection() == 1
                ? station->getKmMarker() <= previousStation->getKmMarker()
                : station->getKmMarker() >= previousStation->getKmMarker())))) return false;
    if (!train->addSchedule(stationID, arrival, departure, track)) return false;
    train->bumpScheduleRevision();
    ++structureRevision;
    // Kiểm tra và tái điều phối ngay để mọi nơi gọi API đều được xử lý xung đột.
    resolveConflictAndScheduleSiding(stationList);
    return true;
}

bool TrainList::updateStopSchedule(const string& code, int stationID, int arrival,
                                   int departure, int track,
                                   const StationList* stationList) {
    TrainNode* train = findTrainByCode(code);
    if (!train || arrival < 0 || departure < arrival || track < 1) return false;
    LinkedList<StopScheduleNode*>::Node* target = train->getHeadSchedule();
    while (target && target->data->getStationID() != stationID) target = target->next;
    StationNode* station = stationList ? stationList->findStationByID(stationID) : nullptr;
    if (!target || !station || track > station->getMaxTracks()) return false;

    StopScheduleNode* previous = train->findPreviousStop(target->data);
    StopScheduleNode* next = target->next ? target->next->data : nullptr;
    StationNode* previousStation = previous && stationList
        ? stationList->findStationByID(previous->getStationID()) : nullptr;
    StationNode* nextStation = next && stationList
        ? stationList->findStationByID(next->getStationID()) : nullptr;
    if ((previous && (arrival < previous->plannedDeparture || !previousStation ||
            (train->getDirection() == 1
                ? station->getKmMarker() <= previousStation->getKmMarker()
                : station->getKmMarker() >= previousStation->getKmMarker()))) ||
        (next && (departure > next->plannedArrival || !nextStation ||
            (train->getDirection() == 1
                ? station->getKmMarker() >= nextStation->getKmMarker()
                : station->getKmMarker() <= nextStation->getKmMarker())))) return false;

    *target->data = StopSchedule(stationID, arrival, departure, track);
    train->bumpScheduleRevision();
    ++structureRevision;
    return true;
}

bool TrainList::removeStopSchedule(const string& code, int stationID) {
    TrainNode* train = findTrainByCode(code);
    if (!train || train->schedule.getSize() <= 2) return false;
    LinkedList<StopScheduleNode*>::Node* target = train->getHeadSchedule();
    while (target && target->data->getStationID() != stationID) target = target->next;
    if (!target || !target->next || target == train->getHeadSchedule() || target->data->pass) return false;
    auto& stop = *target->data;
    const int dwell = stop.plannedDeparture - stop.plannedArrival;
    stop.pass = true;
    stop.plannedDeparture = stop.plannedArrival;
    for (auto* next = target->next; next; next = next->next) {
        next->data->plannedArrival -= dwell;
        next->data->plannedDeparture -= dwell;
    }
    train->bumpScheduleRevision();
    ++structureRevision;
    return true;
}

bool TrainList::retireStation(int id, StationList& stations) {
    if (hasMaintenanceForStation(id)) return false;
    for (auto* row = trains.getHead(); row; row = row->next) {
        auto* first = row->data->getHeadSchedule();
        auto* last = row->data->getTailSchedule();
        if (first && (first->data->stationID == id || last->data->stationID == id)) return false;
    }
    if (!stations.removeStation(id)) return false;
    for (auto* row = trains.getHead(); row; row = row->next) {
        auto* train = row->data;
        for (auto* node = train->getHeadSchedule(); node; node = node->next) {
            if (node->data->stationID != id) continue;
            if (!node->data->pass) removeStopSchedule(train->getTrainCode(), id);
            delete node->data;
            train->schedule.removeNode(node);
            train->bumpScheduleRevision();
            break;
        }
    }
    ++structureRevision;
    resolveConflictAndScheduleSiding(&stations);
    return true;
}

bool TrainList::hasStationStop(int stationID) const {
    for (LinkedList<TrainNode*>::Node* trainNode = trains.getHead(); trainNode; trainNode = trainNode->next) {
        for (LinkedList<StopScheduleNode*>::Node* stop = trainNode->data->getHeadSchedule(); stop; stop = stop->next) {
            if (stop->data->getStationID() == stationID) return true;
        }
    }
    return false;
}

bool TrainList::hasTrackAbove(int stationID, int track) const {
    for (LinkedList<TrainNode*>::Node* trainNode = trains.getHead(); trainNode; trainNode = trainNode->next) {
        for (LinkedList<StopScheduleNode*>::Node* stop = trainNode->data->getHeadSchedule(); stop; stop = stop->next) {
            if (stop->data->getStationID() == stationID && stop->data->getTrackUsed() > track) return true;
        }
    }
    return false;
}

bool TrainList::hasMaintenanceForStation(int stationID) const {
    for (int i = 0; i < maintenanceCount; ++i) {
        const MaintenanceWindow& window = maintenanceWindows[i];
        if ((window.resourceType != 1) &&
            window.firstID == stationID) return true;
        if (window.resourceType == 1 &&
            (window.firstID == stationID || window.secondID == stationID)) return true;
    }
    return false;
}

bool TrainList::hasMaintenanceBlockForStation(int stationID) const {
    for (int i = 0; i < maintenanceCount; ++i) {
        const MaintenanceWindow& window = maintenanceWindows[i];
        if (window.resourceType == 1 &&
            (window.firstID == stationID || window.secondID == stationID)) return true;
    }
    return false;
}

bool TrainList::hasMaintenanceTrackAbove(int stationID, int track) const {
    for (int i = 0; i < maintenanceCount; ++i) {
        const MaintenanceWindow& window = maintenanceWindows[i];
        if (window.resourceType == 2 && window.firstID == stationID &&
            window.secondID > track) return true;
    }
    return false;
}

bool TrainList::addMaintenance(const string& resource, int firstID, int secondID,
                               int startMinute, int endMinute) {
    int type = -1;
    if (resource == "STATION") type = 0;
    else if (resource == "BLOCK") type = 1;
    else if (resource == "TRACK") type = 2;
    else if (resource == "SERVICE") type = 3;
    if (type < 0 || firstID <= 0 || startMinute < 0 ||
        endMinute <= startMinute ||
        (type == 2 && secondID < 1) ||
        (type == 1 && (secondID <= 0 || firstID == secondID))) return false;
    if (type == 1 && firstID > secondID) {
        const int temp = firstID;
        firstID = secondID;
        secondID = temp;
    }
    for (int i = 0; i < maintenanceCount; ++i) {
        const MaintenanceWindow& existing = maintenanceWindows[i];
        if (existing.resourceType == type && existing.firstID == firstID &&
            existing.secondID == secondID && existing.startMinute == startMinute &&
            existing.endMinute == endMinute) return true;
    }
    if (maintenanceCount >= MAX_MAINTENANCE_WINDOWS) return false;
    maintenanceWindows[maintenanceCount++] =
        {type, firstID, secondID, startMinute, endMinute};
    return true;
}

bool TrainList::removeMaintenance(const string& resource, int firstID, int secondID,
                                 int startMinute, int endMinute) {
    int type = -1;
    if (resource == "STATION") type = 0;
    else if (resource == "BLOCK") type = 1;
    else if (resource == "TRACK") type = 2;
    else if (resource == "SERVICE") type = 3;
    if (type < 0) return false;
    if (type == 1 && firstID > secondID) {
        const int temp = firstID;
        firstID = secondID;
        secondID = temp;
    }
    for (int i = 0; i < maintenanceCount; ++i) {
        const MaintenanceWindow& existing = maintenanceWindows[i];
        if (existing.resourceType == type && existing.firstID == firstID &&
            existing.secondID == secondID && existing.startMinute == startMinute &&
            existing.endMinute == endMinute) {
            for (int j = i + 1; j < maintenanceCount; ++j) {
                maintenanceWindows[j - 1] = maintenanceWindows[j];
            }
            --maintenanceCount;
            return true;
        }
    }
    return false;
}

bool TrainList::isUnderMaintenanceAt(const string& resource, int firstID,
                                     int secondID, int minute) const {
    int type = -1;
    if (resource == "STATION") type = 0;
    else if (resource == "BLOCK") type = 1;
    else if (resource == "TRACK") type = 2;
    else if (resource == "SERVICE") type = 3;
    if (type < 0) return false;
    if (type == 1 && firstID > secondID) {
        const int temp = firstID;
        firstID = secondID;
        secondID = temp;
    }
    for (int i = 0; i < maintenanceCount; ++i) {
        const MaintenanceWindow& repair = maintenanceWindows[i];
        if (repair.resourceType == type && repair.firstID == firstID &&
            repair.secondID == secondID && minute >= repair.startMinute &&
            minute < repair.endMinute) return true;
    }
    return false;
}

void TrainList::addConflictLog(const string& logMessage) {
    if (logCount < MAX_LOGS) {
        const int insertIndex = (logStart + logCount) % MAX_LOGS;
        conflictLogs[insertIndex] = logMessage;
        ++logCount;
    } else {
        conflictLogs[logStart] = logMessage;
        logStart = (logStart + 1) % MAX_LOGS;
    }
}

string TrainList::getLog(int index) const {
    if (index < 0 || index >= logCount) return "";
    return conflictLogs[(logStart + index) % MAX_LOGS];
}

int TrainList::findAvailableTrack(int stationID, int arrival, int departure,
                                        int maxTracks, TrainNode* excludeTrain, int firstTrack) const {

    for (int candidateTrack = firstTrack; candidateTrack <= maxTracks; ++candidateTrack) {
        bool occupied = false;
        const int requestedEnd = departure + HEADWAY;
        for (int i = 0; i < maintenanceCount; ++i) {
            const MaintenanceWindow& repair = maintenanceWindows[i];
            if (repair.resourceType == 0 && repair.firstID == stationID &&
                arrival < repair.endMinute && repair.startMinute < requestedEnd) {
                occupied = true;
                break;
            }
            if (repair.resourceType == 2 && repair.firstID == stationID &&
                repair.secondID == candidateTrack &&
                arrival < repair.endMinute && repair.startMinute < requestedEnd) {
                occupied = true;
                break;
            }
        }
        if (occupied) continue;
        for (LinkedList<TrainNode*>::Node* trainNode = trains.getHead();
             trainNode && !occupied; trainNode = trainNode->next) {
            TrainNode* train = trainNode->data;
            if (train == excludeTrain) continue;

            for (LinkedList<StopScheduleNode*>::Node* stopNode =
                     train->getHeadSchedule(); stopNode; stopNode = stopNode->next) {
                StopScheduleNode* stop = stopNode->data;
                if (stop->getStationID() != stationID ||
                    stop->getTrackUsed() != candidateTrack) continue;
                // Tàu kết thúc hành trình được xem là chiếm chỗ đỗ tại ga cuối.
                if (firstTrack == 2 && !stopNode->next) {
                    occupied = true;
                    break;
                }

                const int overlapStart = arrival > stop->getArrivalMinute()
                    ? arrival : stop->getArrivalMinute();
                const int stopEnd = stop->getDepartureMinute() + HEADWAY;
                const int overlapEnd = requestedEnd < stopEnd
                    ? requestedEnd : stopEnd;
                if (overlapStart < overlapEnd) {
                    occupied = true;
                    break;
                }
            }
        }
        if (!occupied) return candidateTrack;
    }
    return -1;
}

void TrainList::resolveConflictAndScheduleSiding(StationList* stationList) {
    if (!stationList) return;

    logStart = logCount = 0;
    // Rebuild from user input so reopening a resource also removes its delays.
    for (auto* row = trains.getHead(); row; row = row->next) {
        for (auto* node = row->data->getHeadSchedule(); node; node = node->next)
            node->data->resetSchedule();
    }
    for (LinkedList<TrainNode*>::Node* trainNode = trains.getHead();
         trainNode; trainNode = trainNode->next) {
        TrainNode* train = trainNode->data;
        LinkedList<StopScheduleNode*>::Node* lastStopNode = train->getTailSchedule();
        StopScheduleNode* lastStop = lastStopNode ? lastStopNode->data : nullptr;
        StationNode* station = lastStop
            ? stationList->findStationByID(lastStop->getStationID()) : nullptr;
        if (!lastStop || !station || station->getMaxTracks() < 2 ||
            lastStop->getTrackUsed() != 1) continue;
        // Ưu tiên dành ray phụ cho tàu đã kết thúc tuyến để không hiển thị đậu trên ray chính.
        const int parkingEnd = lastStop->getDepartureMinute() + 60;
        const int siding = findAvailableTrack(lastStop->getStationID(),
            lastStop->getArrivalMinute(), parkingEnd, station->getMaxTracks(), train, 2);
        if (siding > 1) {
            lastStop->setTrackUsed(siding);
            addConflictLog("[Ga kết thúc " + to_string(lastStop->getStationID()) +
                           "] " + train->getTrainCode() + " đậu ray phụ " +
                           to_string(siding));
        }
    }

    EventQueue events;
    HashMap<ResourceKey, ScheduleEvent, ResourceKeyHash> activeResources(32);
    // Dời giờ đến có thể kéo dài thời gian chiếm ray ở ga trước và đổi
    // thứ tự cả đoàn tàu. Kiểm tra lại từ đầu với cùng thứ tự khi hòa.
    auto replay = [&]() {
        events.clear();
        activeResources.clear();
        int sequence = 0;
        for (auto* row = trains.getHead(); row; row = row->next)
            pushTrainEvents(events, row->data, sequence, *stationList);
    };
    replay();
    int remaining = 32 * (events.size() + maintenanceCount + 1);
    auto reschedule = [&](TrainNode* changed) {
        changed->bumpScheduleRevision();
        if (--remaining == 0) {
            // Lối thoát cho vòng chờ ở ga thiếu ray. Lập lịch tuần tự
            // sau mọi hạn chế, giữ nguyên giờ gốc trong dữ liệu đầu vào.
            int freeAt = 0;
            for (int i = 0; i < maintenanceCount; ++i)
                freeAt = max(freeAt, maintenanceWindows[i].endMinute);
            for (auto* row = trains.getHead(); row; row = row->next) {
                auto* train = row->data;
                auto* first = train->getHeadSchedule();
                if (!first) continue;
                for (auto* n = first; n; n = n->next) n->data->resetSchedule();
                train->applyDelayPropagation(first->data->stationID,
                    max(0, freeAt - first->data->arrivalMinute));
                freeAt = train->getTailSchedule()->data->departureMinute + max(HEADWAY, FOLLOWING_HEADWAY);
                train->bumpScheduleRevision();
            }
            logStart = logCount = 0;
            addConflictLog("Không hội tụ, chuyển sang chạy tuần tự sau bảo trì");
        }
        replay();
    };

    while (!events.isEmpty()) {
        const ScheduleEvent current = events.top();
        events.pop();

        // Bảo trì được xử lý như một xung đột có thời hạn trước khi chiếm tài nguyên.
        const MaintenanceWindow* blockedByRepair = nullptr;
        int maintenanceEnd = 0;
        for (int i = 0; i < maintenanceCount; ++i) {
            const MaintenanceWindow& repair = maintenanceWindows[i];
            bool matches = false;
            if (repair.resourceType == 0 && current.type == 0) {
                matches = repair.firstID == current.stationID;
            } else if (repair.resourceType == 1 && current.type == 1) {
                const int first = min(current.stationID, current.targetStationID);
                const int second = max(current.stationID, current.targetStationID);
                matches = repair.firstID == first && repair.secondID == second;
            } else if (repair.resourceType == 2 && current.type == 0) {
                matches = repair.firstID == current.stationID &&
                          repair.secondID == current.track;
            }
            if (matches && current.time < repair.endMinute &&
                repair.startMinute < current.endTime &&
                (!blockedByRepair || repair.endMinute > maintenanceEnd)) {
                blockedByRepair = &repair;
                maintenanceEnd = repair.endMinute;
            }
        }

        const bool actualStop = current.type == 0 && current.stationID == current.stop->stationID;
        auto name = [&](int id) {
            auto* station = stationList->findStationByID(id);
            return station ? station->name : to_string(id);
        };
        // Với ga thông qua nội suy, chỉ được chờ tại ga thật trước đó.
        auto hold = [](const ScheduleEvent& e, int wait, const string& reason) {
            const bool atStop = e.type == 0 && e.stationID == e.stop->stationID;
            auto* waiting = atStop ? e.train->findPreviousStop(e.stop) : e.stop;
            if (waiting) {
                waiting->recordWait(reason, wait);
                e.train->applyDelayPropagation(waiting->stationID, wait, false);
            } else {
                e.train->applyDelayPropagation(e.stop->stationID, wait);
            }
        };
        if (blockedByRepair) {
            if (actualStop && blockedByRepair->resourceType == 2) {
                auto* station = stationList->findStationByID(current.stationID);
                const int track = findAvailableTrack(current.stationID, current.time,
                    current.stop->departureMinute, station ? station->getMaxTracks() : 1, current.train);
                if (track > 0) {
                    current.stop->setTrackUsed(track);
                    addConflictLog("[Bảo trì] " + current.train->getTrainCode() +
                        " đổi sang ray " + to_string(track) + " tại " + name(current.stationID));
                    reschedule(current.train);
                    continue;
                }
            }
            const int wait = maintenanceEnd - current.time;
            const string reason = current.type == 1
                ? "Bảo trì " + name(current.stationID) + " – " + name(current.targetStationID)
                : (blockedByRepair->resourceType == 2 ? "Bảo trì ray " : "Phong tỏa ") + name(current.stationID);
            hold(current, wait, reason);
            addConflictLog("[Bảo trì] " + current.train->getTrainCode() +
                " chờ " + to_string(wait) + " phút");
            reschedule(current.train);
            continue;
        }

        if (actualStop && !current.stop->pass) {
            auto* stop = current.stop;
            const int dwell = stop->plannedDeparture - stop->plannedArrival;
            int available = dwell;
            bool suspended = false;
            // Chỉ xét khoảng đón khách dự kiến kể từ lúc tàu đến.
            // Thời gian chờ điều phối sau đó không làm mất lượt đón khách đã hoàn thành.
            for (int i = 0; i < maintenanceCount; ++i) {
                const auto& window = maintenanceWindows[i];
                if (window.resourceType != 3 || window.firstID != current.stationID ||
                    current.time >= window.endMinute ||
                    window.startMinute >= current.time + max(1, dwell)) continue;
                suspended = true;
                available = min(available, max(0, window.startMinute - current.time));
            }
            const int delta = available - stop->commercialMinutes;
            stop->commercialMinutes = available;
            stop->suspended = suspended;
            // Ga đầu/cuối giữ nguyên giờ vận hành; ở ga trung gian chỉ bỏ phần
            // đón khách bị hạn chế, không bỏ phần chờ tài nguyên.
            auto* train = current.train;
            if (delta && train->getHeadSchedule()->data != stop &&
                train->getTailSchedule()->data != stop) {
                train->applyDelayPropagation(current.stationID, delta, false);
                reschedule(train);
                continue;
            }
        }

        const ResourceKey resKey = getEventKey(current);
        const auto* occupied = activeResources.find(resKey);
        if (!occupied) {
            activeResources.insert(resKey, current);
            continue;
        }

        const ScheduleEvent other = *occupied;
        const bool following = current.type == 1 && current.stationID == other.stationID;
        if (!following && other.endTime <= current.time) {
            activeResources.insert(resKey, current);
            continue;
        }
        // Cùng chiều: thứ tự vào và ra đều tăng ít nhất FOLLOWING_HEADWAY, nên chỉ
        // cần so với tàu cuối. endTime đã cộng cùng một khoảng đệm hai bên.
        const int gapWait = max(other.time + FOLLOWING_HEADWAY - current.time,
                                other.endTime + FOLLOWING_HEADWAY - current.endTime);
        if (following && gapWait <= 0) {
            activeResources.insert(resKey, current);
            continue;
        }

        // Heap đã phân xử ưu tiên khi đồng giờ. Không vượt trong khu gian.
        // Khi cạnh tranh ray hay ngược chiều, dùng thứ tự cố định của
        // lịch gốc. Dùng giờ đã dời ở đây dễ tạo vòng nhường lẫn nhau.
        const auto precedes = [](const TrainNode* a, const TrainNode* b) {
            if (a->getPriority() != b->getPriority()) return a->getPriority() < b->getPriority();
            const int x = a->getHeadSchedule()->data->plannedDeparture;
            const int y = b->getHeadSchedule()->data->plannedDeparture;
            return x != y ? x < y : a->trainCode < b->trainCode;
        };
        const bool currentYields = following || precedes(other.train, current.train);
        const ScheduleEvent& yielding = currentYields ? current : other;
        const ScheduleEvent& priority = currentYields ? other : current;
        TrainNode* yieldingTrain = yielding.train;
        TrainNode* priorityTrain = priority.train;
        if (yielding.type == 0) {
            auto* station = stationList->findStationByID(yielding.stationID);
            const int siding = yielding.stationID != yielding.stop->stationID ? -1 :
                findAvailableTrack(yielding.stationID, yielding.time,
                yielding.stop->departureMinute, station ? station->getMaxTracks() : 1, yieldingTrain);
            if (siding != -1) {
                yielding.stop->setTrackUsed(siding);
                addConflictLog("[Ga " + to_string(yielding.stationID) + "] " +
                    yieldingTrain->getTrainCode() + " vào ray " + to_string(siding));
            } else {
                const int wait = priority.endTime - yielding.time;
                hold(yielding, wait, "Chờ ray " + name(yielding.stationID));
                addConflictLog("[Ga " + to_string(yielding.stationID) + "] " +
                    yieldingTrain->getTrainCode() + " chờ ray " + to_string(wait) + " phút");
            }
        } else {
            const int wait = following ? gapWait : priority.endTime - yielding.time;
            // Giữ tàu trước lối vào. Lượt quét sau kiểm tra lại ray chờ,
            // giờ vào ga kế tiếp, bảo trì và mọi tàu đi sau.
            hold(yielding, wait, (following ? "Giãn cách với " : "Nhường ") + priorityTrain->getTrainCode());
            addConflictLog("[Khu gian " + to_string(yielding.stationID) + "->" +
                to_string(yielding.targetStationID) + "] " + yieldingTrain->getTrainCode() +
                (following ? " giữ giãn cách với " : " nhường ") +
                priorityTrain->getTrainCode() + " +" + to_string(wait) + " phút");
        }
        reschedule(yieldingTrain);
    }
}

bool TrainList::applyDelayAndReschedule(const string& trainCode, int fromStationID,
                                        int delayMinutes, StationList* stationList) {
    TrainNode* train = findTrainByCode(trainCode);
    if (!train) return false;

    bool delayed = false;
    for (auto* node = train->getHeadSchedule(); node; node = node->next) {
        if (node->data->stationID == fromStationID) delayed = true;
        if (!delayed) continue;
        node->data->plannedArrival += delayMinutes;
        node->data->plannedDeparture += delayMinutes;
    }
    if (delayed) {
        resolveConflictAndScheduleSiding(stationList);
        addConflictLog("[Sự cố] " + trainCode + " bị trễ +" +
            to_string(delayMinutes) + " phút từ Ga " + to_string(fromStationID));
    }
    return delayed;
}
