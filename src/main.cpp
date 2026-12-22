#include "GuiMenu.h"
#include "StationList.h"
#include "TrainList.h"
#include "FileManager.h"
#include <iostream>
#include <filesystem>

using namespace std;

int main(int argc, char* argv[]) {
    string scheduleDirectory = "data";
    if (argc != 1) {
        if (argc != 3 || string(argv[1]) != "--schedule") {
            cerr << "Usage: TrainScheduling [--schedule <directory>]\n";
            return 1;
        }
        scheduleDirectory = argv[2];
        for (const char* file : {"stations.txt", "trains.txt", "timetable_base.txt"}) {
            if (!filesystem::is_regular_file(filesystem::path(scheduleDirectory) / file)) {
                cerr << "Missing schedule file: " << scheduleDirectory << "/" << file << '\n';
                return 1;
            }
        }
    }
    if (!FileManager::normalizeTrainCodes(scheduleDirectory)) {
        cerr << "Cannot normalize train codes in " << scheduleDirectory << '\n';
        return 1;
    }
    StationList stationList;
    TrainList trainList;
    cout << "--> Dang khoi tao va nap du lieu ban dau tu file text...\n";

    // 1. Nạp dữ liệu từ các tập tin .txt
    FileManager::loadStations(scheduleDirectory + "/stations.txt", stationList);
    FileManager::loadTrains(scheduleDirectory + "/trains.txt", trainList);
    // Dữ liệu bảo trì được lưu cùng trains.txt và thao tác trực tiếp trên GUI.
    trainList.resolveConflictAndScheduleSiding(&stationList);

    // Lưu lịch trình sau khi đã giải quyết xung đột.
    FileManager::saveTrains(scheduleDirectory + "/trains.txt", trainList);

    cout << "--> Nap va khu xung dot thanh cong! Dang mo SFML Dashboard...\n";

    // 3. Chạy giao diện đồ họa GUI
    scheduleDirectory = GuiMenu::runGUIMenu(stationList, trainList, scheduleDirectory);

    // 4. Lưu lại dữ liệu an toàn trước khi thoát
    FileManager::saveStations(scheduleDirectory + "/stations.txt", stationList);
    FileManager::saveTrains(scheduleDirectory + "/trains.txt", trainList);
    cout << "Chuong trinh da thoat an toan.\n";
    return 0;
}
