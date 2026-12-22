#include "Calendar.h"
#include "GuiMenu.h"

#include "CarriageNode.h"
#include "FileManager.h"
#include "StationList.h"
#include "StationNode.h"
#include "StopScheduleNode.h"
#include "TrainNode.h"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <filesystem>
#include <fstream>
#include <stdexcept>

using namespace std;
using namespace Ui;

namespace {

string trim(const string& value) {
    string::size_type first = value.find_first_not_of(" \t");
    if (first == string::npos) return "";
    return value.substr(first, value.find_last_not_of(" \t") - first + 1);
}

bool parseInteger(const string& text, int& out) {
    const string value = trim(text);
    if (value.empty()) return false;
    try {
        string::size_type used = 0;
        out = stoi(value, &used);
        return used == value.size();
    } catch (const exception&) {
        return false;
    }
}

bool parseReal(const string& text, double& out) {
    const string value = trim(text);
    if (value.empty()) return false;
    try {
        string::size_type used = 0;
        out = stod(value, &used);
        return used == value.size();
    } catch (const exception&) {
        return false;
    }
}

using Calendar::parseTime;
constexpr const char* resources[] = {"STATION", "BLOCK", "TRACK", "SERVICE"};

string groupDigits(int value) {
    string digits = to_string(value);
    for (int i = static_cast<int>(digits.size()) - 3; i > 0; i -= 3) digits.insert(static_cast<size_t>(i), ".");
    return digits;
}

string priorityName(int priority) {
    if (priority == 1) return "P1 · Tàu khách nhanh";
    if (priority == 2) return "P2 · Tàu khách thường";
    return "P3 · Tàu hàng";
}

const int FIELD_BASE = 9100;

}

RailwayApp::RailwayApp(StationList& stationList, TrainList& trainList, const string& scheduleDirectory)
    : stations(stationList), trains(trainList), scheduleDirectory(scheduleDirectory),
      screen(AppScreen::Stations), running(true),
      noticeIsError(false), noticeTime(0.0f), stationScroll(0), trainScroll(0), windowScroll(0),
      formKind(FormKind::None), formChoiceA(0), formChoiceB(0), formTrack(1),
      formStation(0), formCarriageNo(0), confirmAction(ConfirmAction::None), confirmWindow(-1) {}

void RailwayApp::init() {
    ui.loadFonts();
    map.load("data/map_data.txt");
    const int scheduleEpoch = Calendar::epochDay;
    FileManager::loadTrains(scheduleDirectory + "/timetable_base.txt", baseline);
    Calendar::epochDay = scheduleEpoch;
    trains.resolveConflictAndScheduleSiding(&stations);
    refresh();
    simulation.resetClock(model);
    if (trains.getHead()) selectedTrain = trains.getHead()->data->getTrainCode();
}

void RailwayApp::refresh() {
    model.rebuild(stations, trains, baseline, map);
}

void RailwayApp::setNotice(const string& text, bool isError) {
    notice = text;
    noticeIsError = isError;
    noticeTime = 5.0f;
}

bool RailwayApp::saveAll() {
    const bool ok = FileManager::saveTrains(scheduleDirectory + "/trains.txt", trains) &&
                    FileManager::saveStations(scheduleDirectory + "/stations.txt", stations);
    if (!ok) setNotice("Không ghi được dữ liệu ra file.", true);
    return ok;
}

// ==================== THAO TÁC DỮ LIỆU ====================
void RailwayApp::scanConflicts() {
    trains.resolveConflictAndScheduleSiding(&stations);
    saveAll();
    refresh();
    if (trains.getLogCount() == 0) setNotice("Toàn tuyến không phát sinh xung đột mới.");
    else setNotice("Đã xử lý " + to_string(trains.getLogCount()) + " sự kiện, xem Nhật ký điều phối.");
}

namespace {
struct DatasetChoice {
    const char* label;
    const char* source;
    const char* working;
};
const DatasetChoice datasets[] = {
    {"01 · Bốn tàu hiện tại", "data/schedules/short/01-current", "data/schedules/short-run/01-current"},
    {"02 · Ba tàu, giãn cách và ưu tiên", "data/schedules/short/02-headway", "data/schedules/short-run/02-headway"},
    {"03 · Bốn tàu, bảo trì và sự cố", "data/schedules/short/03-maintenance", "data/schedules/short-run/03-maintenance"},
    {"Xuyên tuyến · Bốn tàu", "data/schedules/full-route", "data/schedules/full-route-run"},
    {"Đánh giá · Tám tàu", "data/schedules/evaluation", "data/schedules/demo-run/evaluation"},
    {"Kiểm thử · Bảy tàu", "data/schedules/test", "data/schedules/demo-run/test"},
    {"Lịch vận hành cũ · Bốn tàu", "data/schedules/previous", "data/schedules/demo-run/previous"}
};
constexpr const char* datasetFiles[] = {"stations.txt", "trains.txt", "timetable_base.txt"};

void prepareDataset(const DatasetChoice& choice) {
    namespace fs = std::filesystem;
    for (const char* file : datasetFiles) {
        if (!fs::is_regular_file(fs::path(choice.source) / file))
            throw runtime_error("Missing source dataset file");
    }
    fs::create_directories(choice.working);
    for (const char* file : datasetFiles) {
        const fs::path target = fs::path(choice.working) / file;
        if (!fs::exists(target)) fs::copy_file(fs::path(choice.source) / file, target);
    }
}
}

bool RailwayApp::reloadData(const string& directory) {
    // Kiểm tra cả ba tệp trước khi thay dữ liệu đang hiển thị.
    const int oldEpoch = Calendar::epochDay;
    try {
        for (const char* file : datasetFiles) {
            ifstream input(directory + "/" + file);
            if (!input) throw runtime_error("Cannot read dataset");
        }
        if (!FileManager::normalizeTrainCodes(directory))
            throw runtime_error("Cannot normalize train codes");
        StationList checkedStations;
        TrainList checkedTrains, checkedBaseline;
        Calendar::epochDay = Calendar::defaultEpoch;
        FileManager::loadStations(directory + "/stations.txt", checkedStations);
        FileManager::loadTrains(directory + "/timetable_base.txt", checkedBaseline);
        FileManager::loadTrains(directory + "/trains.txt", checkedTrains);
        if (!checkedStations.getHead()) throw runtime_error("Empty station list");
        checkedTrains.resolveConflictAndScheduleSiding(&checkedStations);
    } catch (const exception&) {
        Calendar::epochDay = oldEpoch;
        formError = "Không thể nạp bộ dữ liệu. Kiểm tra các tệp trong thư mục.";
        return false;
    }
    Calendar::epochDay = oldEpoch;
    if (directory != scheduleDirectory && !saveAll()) {
        formError = "Không lưu được bộ dữ liệu đang dùng.";
        return false;
    }

    stations.clear();
    trains.clear();
    baseline.clear();
    scheduleDirectory = directory;
    Calendar::epochDay = Calendar::defaultEpoch;
    FileManager::loadStations(directory + "/stations.txt", stations);
    FileManager::loadTrains(directory + "/timetable_base.txt", baseline);
    FileManager::loadTrains(directory + "/trains.txt", trains);
    trains.resolveConflictAndScheduleSiding(&stations);
    stationSearch.clear();
    trainSearch.clear();
    stopSearch.clear();
    selectedTrain = trains.getHead() ? trains.getHead()->data->getTrainCode() : "";
    stationScroll = trainScroll = windowScroll = 0;
    refresh();
    simulation = GraphicalSimulationEngine();
    simulation.resetClock(model);
    setNotice("Đã nạp bộ dữ liệu và điều phối lại lịch.");
    return true;
}

void RailwayApp::drawDatasetPicker() {
    const float x = 420.0f, y = 105.0f, w = 520.0f, h = 558.0f;
    ui.rect(0, 0, DESIGN_W, DESIGN_H, sf::Color(20, 23, 26, 140));
    ui.rect(x, y, w, h, Palette::White);
    ui.text(x + 24, y + 30, "Chọn bộ dữ liệu", FontCondBold, 30, Palette::Ink);
    ui.textFit(x + 24, y + 59, "Đang dùng: " + scheduleDirectory, FontRegular, 14, Palette::Muted, w - 48);
    ui.rect(x + 24, y + 76, w - 48, 2, Palette::Ink);
    if (ui.button(9800, x + 24, y + 91, w - 48, 42, "Nạp lại bộ đang dùng", ButtonStyle::OutlineInk)) {
        if (reloadData(scheduleDirectory)) closeForm();
        return;
    }
    int index = 0;
    for (const auto& choice : datasets) {
        const float rowY = y + 140 + index * 46;
        if (ui.button(9801 + index, x + 24, rowY, w - 48, 40,
                      choice.label, ButtonStyle::Outline, scheduleDirectory == choice.working)) {
            try {
                prepareDataset(choice);
                if (reloadData(choice.working)) closeForm();
            } catch (const exception&) {
                formError = "Không thể chuẩn bị tệp của bộ dữ liệu này.";
            }
            return;
        }
        ++index;
    }
    if (!formError.empty()) ui.textFit(x + 24, y + 478, formError, FontRegular, 14, Palette::Red, w - 48);
    if (ui.button(9810, x + w - 136, y + 502, 112, 40, "Hủy", ButtonStyle::OutlineInk) || ui.keyEscape())
        closeForm();
}

// Đóng hoặc mở tài nguyên trong bộ nhớ, sau đó lưu trực tiếp vào trains.txt.
bool RailwayApp::changeMaintenance(bool opening, const string& resource, int first, int second,
                                   int start, int end, string& error) {
    StationNode* firstStation = stations.findStationByID(first);
    StationNode* secondStation = resource == "BLOCK" ? stations.findStationByID(second) : nullptr;
    bool valid = firstStation != nullptr;
    if (resource == "BLOCK") {
        valid = valid && secondStation && first != second &&
                firstStation->getKmMarker() != secondStation->getKmMarker();
        if (valid) {
            const double low = min(firstStation->getKmMarker(), secondStation->getKmMarker());
            const double high = max(firstStation->getKmMarker(), secondStation->getKmMarker());
            for (LinkedList<StationNode*>::Node* st = stations.getHead(); st; st = st->next) {
                if (st->data->getKmMarker() > low && st->data->getKmMarker() < high) valid = false;
            }
        }
    } else if (resource == "TRACK") {
        valid = valid && second >= 1 && second <= firstStation->getMaxTracks();
    }
    if (!valid) {
        error = resource == "BLOCK" ? "Khu gian phải nối hai ga liền kề và có thật."
                                    : "Ga hoặc số ray không tồn tại.";
        return false;
    }
    if (start < 0 || end <= start) {
        error = "Giờ kết thúc phải sau giờ bắt đầu.";
        return false;
    }

    const bool changed = opening ? trains.removeMaintenance(resource, first, second, start, end)
                                 : trains.addMaintenance(resource, first, second, start, end);
    if (!changed) {
        error = "Không tìm thấy lịch bảo trì này.";
        return false;
    }

    const auto rollback = [&]() {
        if (opening) trains.addMaintenance(resource, first, second, start, end);
        else trains.removeMaintenance(resource, first, second, start, end);
        trains.resolveConflictAndScheduleSiding(&stations);
    };

    trains.resolveConflictAndScheduleSiding(&stations);
    if (!FileManager::saveTrains(scheduleDirectory + "/trains.txt", trains)) {
        rollback();
        error = "Không ghi được trains.txt, đã khôi phục trạng thái.";
        return false;
    }
    refresh();
    return true;
}

// ==================== KHUNG CHUNG ====================
void RailwayApp::drawHeader() {
    ui.text(32.0f, 44.0f, "Điều hành Đường sắt Tuyến đơn", FontCondBold, 28.0f, Palette::Ink);

    const char* const labels[5] = {"Nhà ga", "Tàu & lịch trình", "Bảo trì & sự cố", "Bản đồ mô phỏng", "Lưu & thoát"};
    float widths[5];
    float total = 16.0f;
    for (int i = 0; i < 5; ++i) {
        widths[i] = ui.textWidth(labels[i], i == 0 ? FontSemi : FontRegular, 15.0f) + 28.0f;
        total += widths[i];
    }
    float x = 1328.0f - total;
    for (int i = 0; i < 5; ++i) {
        const bool current =
            (i == 0 && screen == AppScreen::Stations) ||
            (i == 1 && screen == AppScreen::Trains) ||
            (i == 2 && screen == AppScreen::Maintenance) ||
            (i == 3 && (screen == AppScreen::Map || screen == AppScreen::Chart));
        if (ui.button(100 + i, x, 20.0f, widths[i], 48.0f, labels[i], ButtonStyle::Nav, current)) {
            if (i == 0) screen = AppScreen::Stations;
            else if (i == 1) screen = AppScreen::Trains;
            else if (i == 2) screen = AppScreen::Maintenance;
            else if (i == 3) screen = AppScreen::Map;
            else running = false;
        }
        x += widths[i] + 4.0f;
    }
    ui.rect(32.0f, 68.0f, 1296.0f, 2.0f, Palette::Ink);
}

// In nhật ký: đổi mã ga trong thẻ [..] thành tên ga để dễ đọc.
void RailwayApp::drawLog(float x, float y, float width) {
    float cursor = x + ui.text(x, y, "Nhật ký điều phối", FontCondSemi, 18.0f, Palette::Ink) + 24.0f;
    float row = y;
    const int count = trains.getLogCount();
    if (count == 0) {
        ui.text(cursor, row, "Chưa có sự kiện mới", FontRegular, 14.0f, Palette::Muted);
        return;
    }
    const auto withNames = [&](string value) {
        string out;
        for (string::size_type i = 0; i < value.size();) {
            if (isdigit(static_cast<unsigned char>(value[i])) && (i == 0 || value[i - 1] == ' ' || value[i - 1] == '>')) {
                string::size_type end = i;
                while (end < value.size() && isdigit(static_cast<unsigned char>(value[end]))) ++end;
                const SimStation* st = model.findStation(atoi(value.substr(i, end - i).c_str()));
                out += st ? st->name : value.substr(i, end - i);
                i = end;
            } else {
                out.push_back(value[i++]);
            }
        }
        string::size_type arrow = out.find("->");
        if (arrow != string::npos) out.replace(arrow, 2, " → ");
        if (out.rfind("Ga ", 0) == 0) out.erase(0, 3);
        return out;
    };
    for (int i = count - 1; i >= max(0, count - 4); --i) {
        const string raw = trains.getLog(i);
        const string::size_type close = raw.find(']');
        const string tag = close == string::npos ? "" : withNames(raw.substr(1, close - 1));
        const string body = close == string::npos ? raw : trim(raw.substr(close + 1));
        const float tagW = ui.textWidth(tag, FontRegular, 14.0f);
        const float bodyW = ui.textWidth(body, FontRegular, 14.0f);
        if (cursor + tagW + bodyW + 8.0f > x + width) {
            cursor = x;
            row += 20.0f;
            if (row > y + 40.0f) return;
        }
        ui.text(cursor, row, tag, FontRegular, 14.0f, Palette::Muted);
        ui.text(cursor + tagW + 8.0f, row, body, FontRegular, 14.0f, Palette::Ink);
        cursor += tagW + bodyW + 32.0f;
    }
}

void RailwayApp::drawNotice() {
    if (noticeTime <= 0.0f) return;
    noticeTime -= ui.deltaTime();
    const float width = min(760.0f, ui.textWidth(notice, FontSemi, 15.0f) + 32.0f);
    const float x = (DESIGN_W - width) / 2.0f;
    ui.rect(x, 716.0f, width, 36.0f, noticeIsError ? Palette::Red : Palette::Ink);
    ui.textFit(x + 16.0f, 734.0f, notice, FontSemi, 15.0f, Palette::White, width - 32.0f);
}

// ==================== MÀN NHÀ GA ====================
void RailwayApp::drawStations() {
    const float rowY = 80.0f;
    const double lastKm = model.stationCount() ? model.station(model.stationCount() - 1).km : 0.0;
    const string summary = to_string(model.stationCount()) + " ga · " + groupDigits(static_cast<int>(lastKm)) + " km";
    const float summaryW = ui.text(32.0f, rowY + 22.0f, summary, FontCondSemi, 22.0f, Palette::Ink);

    float x = 32.0f + summaryW + 20.0f;
    x += ui.text(x, rowY + 22.0f, "Tìm ID", FontRegular, 15.0f, Palette::Ink) + 8.0f;
    ui.field(200, x, rowY, 110.0f, 44.0f, stationSearch, "VD: 104");
    x += 122.0f;
    if (ui.button(201, x, rowY, 92.0f, 44.0f, "Thêm ga", ButtonStyle::Solid)) openForm(FormKind::AddStation);

    if (ui.button(206, x + 104, rowY, 180, 44, "Mốc " + Calendar::date(Calendar::epochDay), ButtonStyle::Outline))
        openForm(FormKind::Epoch);

    float right = 1328.0f;
    right -= 124.0f;
    if (ui.button(205, right, rowY, 124.0f, 44.0f, "Mở mô phỏng", ButtonStyle::Accent)) screen = AppScreen::Map;
    right -= 124.0f;
    if (ui.button(204, right, rowY, 112.0f, 44.0f, "Nạp lại từ file", ButtonStyle::Outline)) openForm(FormKind::Dataset);
    right -= 130.0f;
    if (ui.button(202, right, rowY, 118.0f, 44.0f, "Quét xung đột", ButtonStyle::Outline)) scanConflicts();

    simulation.drawStaticMap(ui, map, model, 32.0f, 134.0f);

    const float tableX = 618.0f;
    const float tableW = 710.0f;
    const float tableY = 134.0f;
    const float colId = tableX + 12.0f;
    const float colName = colId + 54.0f;
    const float colKm = colName + 145.0f;
    const float colRay = colKm + 90.0f;
    const float colNote = colRay + 112.0f;
    const float noteW = tableX + tableW - 12.0f - colNote;

    int indexes[SIM_MAX_STATIONS];
    int matches = 0;
    for (int i = 0; i < model.stationCount(); ++i) {
        if (stationSearch.empty() || to_string(model.station(i).id).find(trim(stationSearch)) != string::npos) {
            indexes[matches++] = i;
        }
    }
    const int visible = 18;
    const float rowH = 26.0f;
    if (ui.hovered(tableX, tableY, tableW, 30.0f + visible * rowH)) stationScroll -= static_cast<int>(ui.wheel());
    stationScroll = max(0, min(stationScroll, max(0, matches - visible)));

    ui.rect(tableX, tableY, tableW, 34.0f + visible * rowH, Palette::White);
    ui.rect(tableX, tableY, tableW, 2.0f, Palette::Ink);
    const float headY = tableY + 17.0f;
    ui.text(colId, headY, "ID", FontCondSemi, 16.0f, Palette::Ink);
    ui.text(colName, headY, "Tên ga", FontCondSemi, 16.0f, Palette::Ink);
    ui.text(colKm, headY, "Lý trình", FontCondSemi, 16.0f, Palette::Ink);
    ui.text(colRay, headY, "Số ray", FontCondSemi, 16.0f, Palette::Ink);
    ui.text(colNote, headY, "Ghi chú", FontCondSemi, 16.0f, Palette::Ink);
    ui.rect(tableX, tableY + 32.0f, tableW, 1.0f, Palette::Ink);

    for (int r = 0; r < visible && r + stationScroll < matches; ++r) {
        const SimStation& st = model.station(indexes[r + stationScroll]);
        const float top = tableY + 33.0f + r * rowH;
        const float mid = top + rowH / 2.0f;
        if (ui.hovered(tableX, top, tableW, rowH)) {
            ui.rect(tableX, top, tableW, rowH, Palette::RuleSoft);
            ui.markHand();
        }
        ui.text(colId, mid, to_string(st.id), FontRegular, 14.0f, Palette::Muted);
        ui.textFit(colName, mid, st.name, FontSemi, 15.0f, Palette::Ink, colKm - colName - 6.0f);
        ui.text(colKm, mid, groupDigits(static_cast<int>(st.km)) + " km", FontRegular, 14.0f, Palette::Ink);
        const int ticks = min(st.tracks, 15);
        for (int k = 0; k < ticks; ++k) ui.rect(colRay + k * 6.0f, mid - 7.0f, 4.0f, 14.0f, Palette::Ink);
        ui.text(colRay + ticks * 6.0f + 6.0f, mid, to_string(st.tracks), FontSemi, 14.0f, Palette::Ink);

        const SimWindow* firstWindow = nullptr;
        int windowCount = 0;
        for (int w = 0; w < model.windowCount(); ++w) {
            const SimWindow& window = model.window(w);
            if (window.first != st.id && !(window.type == 1 && window.second == st.id)) continue;
            ++windowCount;
            if (!firstWindow || window.start < firstWindow->start) {
                firstWindow = &window;
            }
        }
        if (firstWindow) {
            const SimWindow& window = *firstWindow;
            string note;
            if (window.type == 3) note = "Ngừng đón khách";
            else if (window.type == 0) note = "Phong tỏa ga";
            else if (window.type == 1) note = "Bảo trì khu gian với " + model.nameOf(window.first == st.id ? window.second : window.first);
            else note = "Bảo trì ray " + to_string(window.second);
            if (windowCount > 1) note += " (+" + to_string(windowCount - 1) + " lịch)";
            ui.textFit(colNote, mid, note, FontSemi, 14.0f, Palette::Red, noteW);
            if (ui.hovered(colNote, top, noteW, rowH)) {
                ui.tooltip(colNote + noteW / 2.0f, top, note);
            }
        } else {
            const string note = st.tracks == 1 ? "Ga xép, không tránh được tàu" : to_string(st.tracks - 1) + " ray tránh";
            ui.textFit(colNote, mid, note, FontRegular, 14.0f, Palette::Muted, noteW);
        }
        if (ui.clicked(tableX, top, tableW, rowH)) openEditStation(st.id);
        ui.rect(tableX, top + rowH - 1.0f, tableW, 1.0f, Palette::RuleSoft);
    }
    ui.rect(tableX, tableY + 33.0f + visible * rowH, tableW, 2.0f, Palette::Ink);

    drawLog(tableX, tableY + 33.0f + visible * rowH + 26.0f, tableW);
}

// ==================== MÀN TÀU & LỊCH TRÌNH ====================
void RailwayApp::drawTrains() {
    const float rowY = 80.0f;
    const float countW = ui.text(32.0f, rowY + 22.0f, to_string(model.trainCount()) + " đoàn tàu", FontCondSemi, 22.0f, Palette::Ink);
    float x = 32.0f + countW + 20.0f;
    x += ui.text(x, rowY + 22.0f, "Tìm mã", FontRegular, 15.0f, Palette::Ink) + 8.0f;
    ui.field(300, x, rowY, 100.0f, 44.0f, trainSearch, "VD: SE1");
    x += 112.0f;
    if (ui.button(301, x, rowY, 92.0f, 44.0f, "Thêm tàu", ButtonStyle::Solid)) openForm(FormKind::AddTrain);

    const float listX = 32.0f;
    const float listW = 330.0f;
    const float listY = 134.0f;
    const float rowH = 68.0f;
    int indexes[SIM_MAX_TRAINS];
    int matches = 0;
    for (int i = 0; i < model.trainCount(); ++i) {
        if (trainSearch.empty() || model.train(i).code.find(trim(trainSearch)) != string::npos) indexes[matches++] = i;
    }
    const int visible = 8;
    if (ui.hovered(listX, listY, listW, visible * rowH)) trainScroll -= static_cast<int>(ui.wheel());
    trainScroll = max(0, min(trainScroll, max(0, matches - visible)));

    ui.rect(listX, listY, listW, 2.0f, Palette::Ink);
    for (int r = 0; r < visible && r + trainScroll < matches; ++r) {
        const SimTrain& train = model.train(indexes[r + trainScroll]);
        const float top = listY + 2.0f + r * rowH;
        const bool selected = train.code == selectedTrain;
        const bool over = ui.hovered(listX, top, listW, rowH);
        const float amount = ui.anim(3000 + indexes[r + trainScroll], over ? 1.0f : 0.0f);
        sf::Color tint = Palette::Hover;
        tint.a = static_cast<uint8_t>(255.0f * amount);
        ui.rect(listX, top, listW, rowH, selected ? Palette::White : tint);
        if (selected) ui.frame(listX, top, listW, rowH, 2.0f, Palette::Ink);
        if (over) ui.markHand();
        if (ui.clicked(listX, top, listW, rowH)) selectedTrain = train.code;

        ui.trainSprite(listX + 12.0f, top + 18.0f, 96.0f, 26.0f, train.priority, train.direction != 1);
        ui.text(listX + 122.0f, top + 21.0f, train.code, FontCondBold, 24.0f, Palette::Ink);
        const string route = train.stopCount > 1
            ? model.nameOf(train.stops[0].stationID) + " → " + model.nameOf(train.stops[train.stopCount - 1].stationID)
            : "Chưa có lịch";
        ui.textFit(listX + 122.0f, top + 47.0f, route, FontRegular, 14.0f, Palette::Muted, listW - 134.0f);
        if (!selected) ui.rect(listX, top + rowH - 1.0f, listW, 1.0f, Palette::Rule);
    }

    const SimTrain* current = nullptr;
    int currentIndex = -1;
    for (int i = 0; i < model.trainCount(); ++i) {
        if (model.train(i).code == selectedTrain) {
            current = &model.train(i);
            currentIndex = i;
        }
    }
    (void)currentIndex;
    const float detailX = 386.0f;
    const float detailW = 942.0f;
    if (!current) {
        ui.text(detailX, 160.0f, "Chọn một đoàn tàu ở danh sách bên trái.", FontRegular, 15.0f, Palette::Muted);
        return;
    }

    const TrainNode* source = trains.findTrainByCode(current->code);
    float right = 1328.0f;
    right -= 116.0f;
    if (ui.button(304, right, rowY, 116.0f, 44.0f, "Bãi bỏ chuyến", ButtonStyle::Danger)) {
        confirmAction = ConfirmAction::RemoveTrain;
        confirmText = "Bãi bỏ chuyến " + current->code + "? Toàn bộ lịch của tàu này sẽ bị xóa.";
        openForm(FormKind::Confirm);
    }
    right -= 148.0f;
    if (ui.button(303, right, rowY, 136.0f, 44.0f, "Thêm điểm dừng", ButtonStyle::Outline)) openForm(FormKind::AddStop);
    right -= 100.0f;
    if (ui.button(302, right, rowY, 88.0f, 44.0f, "Gán toa", ButtonStyle::Outline)) openForm(FormKind::AddCarriage);
    right -= 94.0f;
    if (ui.button(306, right, rowY, 82.0f, 44.0f, "Sửa tàu", ButtonStyle::Outline)) openEditTrain(current->code);

    const float codeW = ui.text(detailX, 152.0f, current->code, FontCondBold, 30.0f, Palette::Ink);
    ui.text(detailX + codeW + 12.0f, 154.0f,
            (source ? source->getTrainTypeName() + " · " : "") +
            string(current->direction == 1 ? "Bắc → Nam" : "Nam → Bắc") +
            " · " + priorityName(current->priority),
            FontRegular, 15.0f, Palette::Muted);

    // Các toa xe của đoàn tàu.
    float chipX = detailX;
    if (source) {
        for (LinkedList<CarriageNode*>::Node* c = source->getHeadCarriage(); c; c = c->next) {
            const string label = "Toa " + to_string(c->data->getCarriageNo()) + " · " + c->data->getType();
            const float w = ui.textWidth(label, FontRegular, 14.0f) + 18.0f;
            if (chipX + w > detailX + detailW) break;
            if (ui.button(3100 + c->data->getCarriageNo(), chipX, 172.0f, w, 24.0f,
                          label, ButtonStyle::Outline)) {
                openEditCarriage(current->code, c->data->getCarriageNo());
            }
            chipX += w + 8.0f;
        }
    }
    const float searchX = detailX + detailW - 100.0f;
    ui.text(searchX - 8.0f, 184.0f, "Tìm ID ga", FontRegular, 14.0f, Palette::Ink, Align::Right);
    ui.field(305, searchX, 170.0f, 100.0f, 28.0f, stopSearch, "VD: 105", FontRegular, 14.0f);

    const float tableY = 204.0f;
    const float colId = detailX + 12.0f;
    const float colName = colId + 44.0f;
    const float colArr = colName + 120.0f;
    const float colDep = colArr + 130.0f;
    const float colBase = colDep + 130.0f;
    const float colRay = colBase + 130.0f;
    const float colLate = colRay + 64.0f;
    const float stopH = 26.0f;

    ui.rect(detailX, tableY, detailW, 34.0f + 18.0f * stopH, Palette::White);
    ui.rect(detailX, tableY, detailW, 2.0f, Palette::Ink);
    const float headY = tableY + 17.0f;
    ui.text(colId, headY, "ID", FontCondSemi, 16.0f, Palette::Ink);
    ui.text(colName, headY, "Ga", FontCondSemi, 16.0f, Palette::Ink);
    ui.text(colArr, headY, "Giờ đến", FontCondSemi, 16.0f, Palette::Ink);
    ui.text(colDep, headY, "Giờ đi", FontCondSemi, 16.0f, Palette::Ink);
    ui.text(colBase, headY, "Lịch công bố", FontCondSemi, 16.0f, Palette::Ink);
    ui.text(colRay, headY, "Ray", FontCondSemi, 16.0f, Palette::Ink);
    ui.text(colLate + 110, headY, "Hoạt động", FontCondSemi, 16, Palette::Ink);
    ui.text(colLate, headY, "Chờ thêm", FontCondSemi, 16.0f, Palette::Ink);
    ui.rect(detailX, tableY + 32.0f, detailW, 1.0f, Palette::Ink);

    int row = 0;
    for (int s = 0; s < current->stopCount && row < 18; ++s) {
        const SimStop& stop = current->stops[s];
        if (!stopSearch.empty() && to_string(stop.stationID).find(trim(stopSearch)) == string::npos) continue;
        const float top = tableY + 33.0f + row * stopH;
        const float mid = top + stopH / 2.0f;
        const bool over = ui.hovered(detailX, top, detailW, stopH);
        const float amount = ui.anim(3200 + s, over ? 1.0f : 0.0f);
        sf::Color tint = Palette::Hover;
        tint.a = static_cast<uint8_t>(255.0f * amount);
        ui.rect(detailX, top, detailW, stopH - 1.0f, tint);
        if (over) ui.markHand();
        if (ui.clicked(detailX, top, detailW, stopH)) openEditStop(current->code, stop.stationID);

        ui.text(colId, mid, to_string(stop.stationID), FontRegular, 14.0f, Palette::Muted);
        ui.text(colName, mid, model.nameOf(stop.stationID), FontSemi, 15.0f, Palette::Ink);
        ui.text(colArr, mid, formatMinute(stop.arrival), FontRegular, 14.0f, Palette::Ink);
        ui.text(colDep, mid, formatMinute(stop.departure), FontRegular, 14.0f, Palette::Ink);
        ui.text(colBase, mid, stop.hasBase ? formatMinute(stop.baseDeparture) : "—", FontRegular, 14.0f, Palette::Muted);
        ui.text(colRay, mid, to_string(stop.track), FontRegular, 14.0f, Palette::Ink);
        ui.textFit(colLate + 110, mid, stop.serviceLabel(), FontSemi, 14,
                   stop.suspended ? Palette::Red : stop.pass ? Palette::Blue : Palette::Muted,
                   detailX + detailW - (colLate + 110) - 52.0f);
        const int wait = model.addedWait(*current, s);
        if (stop.commercialMinutes > 0 && (wait > 0 || stop.suspended) && ui.hovered(colLate + 110, top,
                detailX + detailW - colLate - 110, stopH)) {
            ui.tooltip(colLate + 110, top, "Đón khách: " + formatDuration(stop.commercialMinutes) +
                " · Chờ điều phối: " + formatDuration(wait));
        }
        if (wait > 0) {
            ui.text(colLate, mid, formatDuration(wait), FontSemi, 14.0f, Palette::Red);
            if (!stop.waitNotes.empty() && ui.hovered(colLate, top, 110.0f, stopH))
                ui.tooltip(colLate, top, stop.waitNotes);
        }
        if (amount > 0.5f) ui.text(detailX + detailW - 12.0f, mid, "Sửa", FontSemi, 14.0f, Palette::Blue, Align::Right);
        ui.rect(detailX, top + stopH - 1.0f, detailW, 1.0f, Palette::RuleSoft);
        ++row;
    }
    ui.rect(detailX, tableY + 33.0f + 18.0f * stopH, detailW, 2.0f, Palette::Ink);
}

// ==================== MÀN BẢO TRÌ ====================
void RailwayApp::drawMaintenance() {
    const float rowY = 80.0f;
    ui.text(32.0f, rowY + 22.0f, to_string(model.windowCount()) + " lịch bảo trì", FontCondSemi, 22.0f, Palette::Ink);

    if (ui.button(401, 1110.0f, rowY, 218.0f, 44.0f, "Thêm lịch bảo trì", ButtonStyle::Solid)) openForm(FormKind::CloseResource);
    if (ui.button(402, 990.0f, rowY, 108.0f, 44.0f, "Báo tàu trễ", ButtonStyle::Outline)) openForm(FormKind::ReportDelay);

    const float tableX = 32.0f;
    const float tableW = 1296.0f;
    const float tableY = 134.0f;
    const float rowH = 44.0f;
    const int visible = 11;
    const float colMark = tableX + 12.0f;
    const float colKind = colMark + 44.0f;
    const float colWhere = colKind + 130.0f;
    const float colFrom = colWhere + 420.0f;
    const float colTo = colFrom + 150.0f;
    const float colState = colTo + 150.0f;

    if (ui.hovered(tableX, tableY, tableW, 33.0f + visible * rowH)) windowScroll -= static_cast<int>(ui.wheel());
    windowScroll = max(0, min(windowScroll, max(0, model.windowCount() - visible)));

    ui.rect(tableX, tableY, tableW, 34.0f + visible * rowH, Palette::White);
    ui.rect(tableX, tableY, tableW, 2.0f, Palette::Ink);
    const float headY = tableY + 17.0f;
    ui.text(colKind, headY, "Loại", FontCondSemi, 16.0f, Palette::Ink);
    ui.text(colWhere, headY, "Vị trí", FontCondSemi, 16.0f, Palette::Ink);
    ui.text(colFrom, headY, "Từ", FontCondSemi, 16.0f, Palette::Ink);
    ui.text(colTo, headY, "Đến", FontCondSemi, 16.0f, Palette::Ink);
    ui.text(colState, headY, "Trạng thái", FontCondSemi, 16.0f, Palette::Ink);
    ui.rect(tableX, tableY + 32.0f, tableW, 1.0f, Palette::Ink);

    if (model.windowCount() == 0) {
        ui.text(tableX + tableW / 2.0f, tableY + 120.0f, "Hiện chưa có lịch bảo trì nào.", FontRegular, 15.0f, Palette::Muted, Align::Center);
    }
    const double now = simulation.minute();
    const char* const kinds[4] = {"Phong tỏa ga", "Khu gian", "Ray", "Ngừng đón khách"};
    for (int r = 0; r < visible && r + windowScroll < model.windowCount(); ++r) {
        const int index = r + windowScroll;
        const SimWindow& w = model.window(index);
        const float top = tableY + 33.0f + r * rowH;
        const float mid = top + rowH / 2.0f;
        ui.hazard(colMark, mid - 5.0f, 30.0f, 10.0f);
        ui.text(colKind, mid, kinds[max(0, min(3, w.type))], FontRegular, 15.0f, Palette::Ink);
        ui.textFit(colWhere, mid, w.label, FontSemi, 15.0f, Palette::Ink, 410.0f);
        ui.text(colFrom, mid, formatMinute(w.start), FontRegular, 15.0f, Palette::Ink);
        ui.text(colTo, mid, formatMinute(w.end), FontRegular, 15.0f, Palette::Ink);
        const bool activeNow = now >= w.start && now < w.end;
        const string state = activeNow ? "Đang bảo trì" : (now < w.start ? "Sắp tới" : "Đã xong");
        ui.text(colState, mid, state, activeNow ? FontSemi : FontRegular, 15.0f, activeNow ? Palette::Red : Palette::Muted);
        if (ui.button(4100 + index, tableX + tableW - 112.0f, top + 5.0f, 100.0f, 34.0f, "Mở lại", ButtonStyle::Outline)) {
            confirmAction = ConfirmAction::ReopenWindow;
            confirmWindow = index;
            confirmText = "Mở lại " + w.label + " (" + formatMinute(w.start) + " – " + formatMinute(w.end) + ")?";
            openForm(FormKind::Confirm);
        }
        ui.rect(tableX, top + rowH - 1.0f, tableW, 1.0f, Palette::RuleSoft);
    }
    ui.rect(tableX, tableY + 33.0f + visible * rowH, tableW, 2.0f, Palette::Ink);
    drawLog(tableX, tableY + 33.0f + visible * rowH + 26.0f, tableW);
}

// ==================== MÀN TIẾN TRÌNH TÀU ====================
void RailwayApp::drawChart() {
    int order[SIM_MAX_TRAINS];
    int delays[SIM_MAX_TRAINS];
    int lateCount = 0;
    for (int t = 0; t < model.trainCount(); ++t) {
        const SimTrain& train = model.train(t);
        const int total = train.stopCount ? model.stopDelay(train, train.stopCount - 1) : 0;
        delays[t] = total;
        if (total > 0) ++lateCount;
        int slot = t;
        while (slot > 0 && delays[order[slot - 1]] < total) {
            order[slot] = order[slot - 1];
            --slot;
        }
        order[slot] = t;
    }

    string headline = "Chưa có đoàn tàu nào";
    if (model.trainCount() > 0) {
        const SimTrain& worst = model.train(order[0]);
        if (lateCount == model.trainCount()) {
            headline = "Cả " + to_string(lateCount) + " tàu đều trễ, " + worst.code + " trễ nhiều nhất: " + formatDuration(delays[order[0]]);
        } else if (lateCount > 0) {
            headline = to_string(lateCount) + " trên " + to_string(model.trainCount()) + " tàu bị trễ, " + worst.code + " trễ nhiều nhất: " + formatDuration(delays[order[0]]);
        } else {
            headline = "Tất cả các tàu đều đúng giờ";
        }
    }
    ui.text(32.0f, 96.0f, headline, FontCondBold, 30.0f, Palette::Ink);
    ui.text(32.0f, 124.0f, "Mỗi hàng là một tàu, thời gian chạy từ trái sang phải. Đoạn đỏ là lúc tàu phải chờ thêm so với lịch.",
            FontRegular, 15.0f, Palette::Body);
    if (ui.button(500, 1188.0f, 80.0f, 70.0f, 44.0f, "Bản đồ", ButtonStyle::Segment, false)) screen = AppScreen::Map;
    ui.button(501, 1258.0f, 80.0f, 70.0f, 44.0f, "Đồ thị", ButtonStyle::Segment, true);

    float legendX = 32.0f;
    const float legendY = 148.0f;
    ui.rect(legendX, legendY - 6.0f, 24.0f, 12.0f, Palette::Blue);
    legendX += 30.0f;
    legendX += ui.text(legendX, legendY, "Tàu chạy, gồm các lần dừng ga theo lịch", FontRegular, 14.0f, Palette::Body) + 20.0f;
    ui.rect(legendX, legendY - 6.0f, 24.0f, 12.0f, Palette::WaitRed);
    legendX += 30.0f;
    legendX += ui.text(legendX, legendY, "Chờ thêm do điều phối", FontRegular, 14.0f, Palette::Body) + 20.0f;
    ui.rect(legendX, legendY - 2.0f, 24.0f, 4.0f, Palette::Stone);
    legendX += 30.0f;
    ui.text(legendX, legendY, "Lịch công bố", FontRegular, 14.0f, Palette::Body);

    const float chartY = 160.0f;
    const float labelX = 44.0f;
    const float plotX = 180.0f;
    const float plotW = 1000.0f;
    const float lateX = 1316.0f;
    const int rows = min(model.trainCount(), 8);
    const float rowH = rows > 0 ? max(46.0f, min(72.0f, 288.0f / rows)) : 72.0f;
    const float axisH = 44.0f;
    const float chartH = 2.0f + axisH + rows * rowH;

    int rangeStart = model.firstMinute();
    int rangeEnd = model.lastMinute();
    rangeStart = rangeStart / 360 * 360;
    rangeEnd = (rangeEnd + 359) / 360 * 360;
    if (rangeEnd <= rangeStart) rangeEnd = rangeStart + 360;
    const auto X = [&](double minute) { return plotX + static_cast<float>((minute - rangeStart) / (rangeEnd - rangeStart)) * plotW; };

    ui.rect(32.0f, chartY, 1296.0f, chartH, Palette::White);
    ui.rect(32.0f, chartY, 1296.0f, 2.0f, Palette::Ink);
    ui.rect(32.0f, chartY + chartH, 1296.0f, 2.0f, Palette::Ink);

    const int dayStep = max(1, (rangeEnd - rangeStart) / 14400 + 1);
    const int tickStep = dayStep > 1 ? dayStep * 1440 : rangeEnd - rangeStart > 5000 ? 720 : 360;
    for (int day = rangeStart / 1440; day * 1440 < rangeEnd; day += dayStep) {
        const int from = max(rangeStart, day * 1440);
        const int to = min(rangeEnd, (day + 1) * 1440);
        ui.text(X((from + to) / 2.0), chartY + 16.0f, Calendar::date(Calendar::epochDay + day), FontSemi, 15.0f, Palette::Ink, Align::Center);
    }
    const float rowsTop = chartY + 2.0f + axisH;
    for (int tick = rangeStart; tick <= rangeEnd; tick += tickStep) {
        const float tx = X(tick);
        ui.text(tx, chartY + 36.0f, formatMinute(tick).substr(11), FontRegular, 13.0f, Palette::Muted, Align::Center);
        ui.rect(tx, rowsTop, 1.0f, rows * rowH, tick % 1440 == 0 ? Palette::Rule : sf::Color(238, 240, 241));
    }

    struct WaitRow { int train; int stop; int minutes; };
    WaitRow waits[64];
    int waitCount = 0;

    for (int r = 0; r < rows; ++r) {
        const int t = order[r];
        const SimTrain& train = model.train(t);
        const float y = rowsTop + r * rowH;
        ui.rect(32.0f, y, 1296.0f, 1.0f, Palette::RuleSoft);
        ui.text(labelX, y + rowH / 2.0f - 9.0f, train.code, FontCondBold, 24.0f, Palette::Ink);
        if (train.stopCount < 2) continue;
        const SimStop& first = train.stops[0];
        const SimStop& last = train.stops[train.stopCount - 1];
        ui.textFit(labelX, y + rowH / 2.0f + 13.0f, model.nameOf(first.stationID) + " → " + model.nameOf(last.stationID),
                   FontRegular, 13.0f, Palette::Muted, 128.0f);
        ui.text(lateX, y + rowH / 2.0f - 9.0f, delays[t] > 0 ? "Trễ " + formatDuration(delays[t]) : "Đúng giờ", FontSemi, 15.0f, Palette::Ink, Align::Right);
        ui.text(lateX, y + rowH / 2.0f + 11.0f, "Đến " + formatMinute(last.arrival), FontRegular, 13.0f, Palette::Muted, Align::Right);

        ui.rect(X(first.baseDeparture), y + 10.0f, X(last.baseDeparture) - X(first.baseDeparture), 4.0f, Palette::Stone);

        const auto segment = [&](double from, double to, sf::Color color, const string& tip) {
            if (to <= from) return;
            const float left = X(from);
            const float width = max(4.0f, X(to) - left - 2.0f);
            ui.rect(left, y + 20.0f, width, 24.0f, color);
            if (ui.hovered(left, y + 20.0f, width, 24.0f)) ui.tooltip(left + width / 2.0f, y + 18.0f, tip);
        };

        double cursor = first.departure - model.addedWait(train, 0);
        for (int s = 0; s < train.stopCount - 1; ++s) {
            const int wait = model.addedWait(train, s);
            if (wait <= 0) continue;
            const double to = train.stops[s].departure;
            const double from = to - wait;
            const string station = model.nameOf(train.stops[s].stationID);
            segment(cursor, from, Palette::Blue, "Chạy từ " + formatMinute(cursor) + " đến " + formatMinute(from));
            segment(from, to, Palette::WaitRed, "Chờ ở " + station + " " + formatDuration(wait) + ", từ " + formatMinute(from) + " đến " + formatMinute(to) + " · " + model.waitReason(t, s));
            if (wait >= 60 && rowH >= 66.0f) {
                const string note = station + " · " + formatDuration(wait);
                const float noteW = ui.textWidth(note, FontSemi, 13.0f) + 6.0f;
                const float noteX = X((from + to) / 2.0) - noteW / 2.0f;
                ui.rect(noteX, y + 47.0f, noteW, 18.0f, Palette::White);
                ui.text(noteX + 3.0f, y + 56.0f, note, FontSemi, 13.0f, Palette::Ink);
            }
            if (waitCount < 64) waits[waitCount++] = {t, s, wait};
            cursor = to;
        }
        segment(cursor, last.arrival, Palette::Blue, "Chạy từ " + formatMinute(cursor) + " đến " + formatMinute(last.arrival));
    }

    for (int i = 1; i < waitCount; ++i) {
        const WaitRow item = waits[i];
        int j = i - 1;
        while (j >= 0 && waits[j].minutes < item.minutes) {
            waits[j + 1] = waits[j];
            --j;
        }
        waits[j + 1] = item;
    }

    float y = chartY + chartH + 24.0f;
    ui.text(32.0f, y, "Vì sao tàu phải chờ", FontCondSemi, 22.0f, Palette::Ink);
    y += 16.0f;
    const int visibleWaitRows = max(0, static_cast<int>((738.0f - y) / 30.0f));
    const int shown = min(waitCount, min(10, visibleWaitRows * 2));
    const float columnW = 632.0f;
    if (shown == 0) ui.text(32.0f, y + 15.0f, "Không có tàu nào phải chờ thêm.", FontRegular, 15.0f, Palette::Muted);
    for (int i = 0; i < shown; ++i) {
        const int column = i % 2;
        const float cx = 32.0f + column * (columnW + 32.0f);
        const float cy = y + (i / 2) * 30.0f;
        const float mid = cy + 15.0f;
        ui.rect(cx, cy, columnW, 1.0f, Palette::Rule);
        const SimTrain& train = model.train(waits[i].train);
        ui.text(cx, mid, train.code, FontSemi, 15.0f, Palette::Ink);
        ui.textFit(cx + 52.0f, mid, model.nameOf(train.stops[waits[i].stop].stationID), FontRegular, 15.0f, Palette::Ink, 90.0f);
        ui.text(cx + 150.0f, mid, formatDuration(waits[i].minutes), FontSemi, 15.0f, Palette::Ink);
        const float ratio = static_cast<float>(waits[i].minutes) / max(1, waits[0].minutes);
        ui.rect(cx + 262.0f, mid - 5.0f, max(3.0f, 80.0f * ratio), 10.0f, Palette::WaitRed);
        ui.textFit(cx + 352.0f, mid, model.waitReason(waits[i].train, waits[i].stop),
                   FontRegular, 15.0f, Palette::Body, columnW - 352.0f);
    }

    ui.text(32.0f, 742.0f,
            "Cùng chiều cách nhau ít nhất " + to_string(TrainList::FOLLOWING_HEADWAY) + " phút khi vào và ra khu gian. Ngược chiều chờ khu gian trống. Mô hình có " +
            to_string(model.stationCount()) + " ga và " + to_string(model.windowCount()) + " lịch bảo trì đang khai báo.",
            FontRegular, 13.0f, Palette::Muted);
}

// ==================== BIỂU MẪU NHẬP LIỆU ====================
void RailwayApp::openForm(FormKind kind) {
    closeSelector();
    formKind = kind;
    for (int i = 0; i < 5; ++i) formValues[i].clear();
    formChoiceA = 0;
    formChoiceB = 0;
    formError.clear();
    ui.clearFocus();
    if (kind == FormKind::AddCarriage || kind == FormKind::AddStop || kind == FormKind::ReportDelay) {
        formValues[0] = selectedTrain;
    }
    if (kind == FormKind::Epoch) {
        formValues[0] = Calendar::date(Calendar::epochDay);
        ui.focus(FIELD_BASE);
    } else if (kind != FormKind::Confirm) ui.focus(FIELD_BASE + (formValues[0].empty() ? 0 : 1));
}

void RailwayApp::openEditStation(int stationID) {
    StationNode* station = stations.findStationByID(stationID);
    if (!station) return;
    openForm(FormKind::EditStation);
    formStation = stationID;
    formValues[0] = station->getName();
    formValues[1] = to_string(station->getKmMarker());
    formValues[2] = to_string(station->getMaxTracks());
    ui.focus(FIELD_BASE);
}

void RailwayApp::openEditTrain(const string& code) {
    TrainNode* train = trains.findTrainByCode(code);
    if (!train) return;
    openForm(FormKind::EditTrain);
    formTrain = code;
    formChoiceA = train->getDirection() == 1 ? 0 : 1;
    formChoiceB = train->getPriority();
}

void RailwayApp::openEditCarriage(const string& code, int carriageNo) {
    TrainNode* train = trains.findTrainByCode(code);
    CarriageNode* carriage = train ? train->findCarriage(carriageNo) : nullptr;
    if (!carriage) return;
    openForm(FormKind::EditCarriage);
    formTrain = code;
    formCarriageNo = carriageNo;
    formValues[0] = carriage->getType();
    ui.focus(FIELD_BASE);
}

void RailwayApp::openEditStop(const string& code, int stationID) {
    const SimTrain* train = nullptr;
    for (int i = 0; i < model.trainCount(); ++i) {
        if (model.train(i).code == code) train = &model.train(i);
    }
    if (!train) return;
    for (int s = 0; s < train->stopCount; ++s) {
        if (train->stops[s].stationID != stationID) continue;
        openForm(FormKind::EditStop);
        formTrain = code;
        formStation = stationID;
        formValues[0] = formatMinute(train->stops[s].plannedArrival);
        formValues[1] = formatMinute(train->stops[s].plannedDeparture);
        formTrack = train->stops[s].plannedTrack;
        formPass = train->stops[s].pass;
        ui.focus(FIELD_BASE);
        return;
    }
}

void RailwayApp::closeForm() {
    closeSelector();
    formKind = FormKind::None;
    confirmAction = ConfirmAction::None;
    ui.clearFocus();
}

bool RailwayApp::isSelector(int field) const {
    if (formKind == FormKind::CloseResource)
        return field == 0 || (field == 1 && formChoiceA == 1);
    if (formKind == FormKind::AddStop || formKind == FormKind::ReportDelay)
        return field == 0 || field == 1;
    return formKind == FormKind::AddCarriage && field == 0;
}

string RailwayApp::selectorLabel(int field) const {
    const string& value = formValues[field];
    if (value.empty()) return "";
    if (field == 0 && formKind != FormKind::CloseResource) return value;
    int id;
    if (!parseInteger(value, id)) return "";
    const StationNode* station = stations.findStationByID(id);
    return station ? value + " · " + station->getName() : "";
}

void RailwayApp::closeSelector() {
    formDropdown = -1;
    formDropdownScroll = 0;
    formDropdownCursor = 0;
    formOptions.clear();
}

void RailwayApp::openSelector(int field) {
    closeSelector();
    formDropdown = field;
    ui.focus(FIELD_BASE + field);

    const auto addStationOption = [&](const StationNode* station) {
        const string id = to_string(station->getStationID());
        formOptions.pushBack({id, id + " · " + station->getName()});
    };
    if (field == 0 && formKind != FormKind::CloseResource) {
        for (auto node = trains.getHead(); node; node = node->next) {
            const TrainNode* train = node->data;
            formOptions.pushBack({train->getTrainCode(), train->getTrainCode()});
        }
    } else if (formKind == FormKind::ReportDelay) {
        const TrainNode* train = trains.findTrainByCode(formValues[0]);
        if (train) {
            for (auto node = train->getHeadSchedule(); node; node = node->next) {
                const StationNode* station = stations.findStationByID(node->data->getStationID());
                if (station) addStationOption(station);
            }
        }
    } else if (formKind == FormKind::CloseResource && field == 1) {
        int firstID;
        const StationNode* first = parseInteger(formValues[0], firstID)
            ? stations.findStationByID(firstID) : nullptr;
        const StationNode* previous = nullptr;
        const StationNode* next = nullptr;
        if (first) {
            // Chỉ có thể chọn một ga ở lý trình liền kề với ga đầu khu gian.
            for (auto node = stations.getHead(); node; node = node->next) {
                const StationNode* station = node->data;
                if (station->getKmMarker() < first->getKmMarker() &&
                    (!previous || station->getKmMarker() > previous->getKmMarker()))
                    previous = station;
                if (station->getKmMarker() > first->getKmMarker() &&
                    (!next || station->getKmMarker() < next->getKmMarker()))
                    next = station;
            }
            // Giữ cả các ID có cùng lý trình với ga liền kề, nếu dữ liệu có.
            for (auto node = stations.getHead(); node; node = node->next) {
                const StationNode* station = node->data;
                if ((previous && station->getKmMarker() == previous->getKmMarker()) ||
                    (next && station->getKmMarker() == next->getKmMarker()))
                    addStationOption(station);
            }
        }
    } else {
        const TrainNode* train = formKind == FormKind::AddStop
            ? trains.findTrainByCode(formValues[0]) : nullptr;
        const auto* tail = train ? train->getTailSchedule() : nullptr;
        const StationNode* last = tail ? stations.findStationByID(tail->data->getStationID()) : nullptr;
        for (auto node = stations.getHead(); node; node = node->next) {
            const StationNode* station = node->data;
            if (formKind == FormKind::AddStop) {
                if (!train) break;
                if (last && (train->getDirection() == 1
                    ? station->getKmMarker() <= last->getKmMarker()
                    : station->getKmMarker() >= last->getKmMarker())) continue;
            }
            addStationOption(station);
        }
    }
    int index = 0;
    for (auto node = formOptions.getHead(); node; node = node->next, ++index) {
        if (node->data.value == formValues[field]) {
            formDropdownCursor = index;
            formDropdownScroll = max(0, index - 6);
            break;
        }
    }
}

void RailwayApp::chooseSelector(const string& value) {
    if (formDropdown == 0 && formValues[0] != value &&
        (formKind == FormKind::AddStop || formKind == FormKind::ReportDelay ||
         formKind == FormKind::CloseResource)) {
        formValues[1].clear();
    }
    formValues[formDropdown] = value;
    formError.clear();
    closeSelector();
}

void RailwayApp::drawSelectorList(float x, float y, float width, bool acceptInput) {
    const int count = formOptions.getSize();
    const int rows = min(7, count);
    const float rowHeight = 32.0f;
    const float listHeight = max(1, rows) * rowHeight;
    const bool scrollable = count > rows;
    const float height = listHeight + (scrollable ? 30.0f : 0.0f);
    y = y + height <= DESIGN_H - 8.0f ? y : y - 44.0f - height;
    if (acceptInput) {
        if (ui.keyEscape() || ui.keyTab()) {
            closeSelector();
            return;
        }
        if (ui.clicked(0, 0, DESIGN_W, DESIGN_H) && !ui.hovered(x, y, width, height)) {
            closeSelector();
            return;
        }
        if (count > 0) {
            if (ui.keyUp() || ui.keyDown()) {
                formDropdownCursor = clamp(formDropdownCursor + (ui.keyDown() ? 1 : -1), 0, count - 1);
                if (formDropdownCursor < formDropdownScroll) formDropdownScroll = formDropdownCursor;
                if (formDropdownCursor >= formDropdownScroll + rows)
                    formDropdownScroll = formDropdownCursor - rows + 1;
            }
            if (ui.hovered(x, y, width, height) && ui.wheel() != 0.0f) {
                const int delta = max(1, static_cast<int>(abs(ui.wheel())));
                formDropdownScroll += ui.wheel() > 0 ? -delta : delta;
            }
        }
    }
    formDropdownScroll = clamp(formDropdownScroll, 0, count - rows);
    if (rows > 0)
        formDropdownCursor = clamp(formDropdownCursor, formDropdownScroll, formDropdownScroll + rows - 1);
    ui.rect(x + 2, y + 3, width, height, Palette::Stone);
    ui.rect(x, y, width, height, Palette::White);
    if (count == 0) {
        ui.textFit(x + 10, y + rowHeight / 2, "Không có lựa chọn phù hợp", FontRegular,
                   14, Palette::Muted, width - 20);
    }
    int index = 0;
    for (auto node = formOptions.getHead(); node; node = node->next, ++index) {
        if (acceptInput && ui.keyEnter() && index == formDropdownCursor) {
            const string value = node->data.value;
            chooseSelector(value);
            return;
        }
        if (index < formDropdownScroll) continue;
        if (index >= formDropdownScroll + rows) break;
        const float top = y + (index - formDropdownScroll) * rowHeight;
        const bool hovered = ui.hovered(x, top, width, rowHeight);
        const bool selected = formValues[formDropdown] == node->data.value;
        if (hovered || index == formDropdownCursor || selected)
            ui.rect(x + 1, top + 1, width - 2, rowHeight - 1, hovered ? Palette::Hover : Palette::Ground);
        ui.textFit(x + 10, top + rowHeight / 2, node->data.label, selected ? FontSemi : FontRegular,
                   15.0f, selected ? Palette::Blue : Palette::Ink, width - 20);
        ui.rect(x, top + rowHeight - 1, width, 1, Palette::RuleSoft);
        if (hovered) ui.markHand();
        if (acceptInput && ui.clicked(x, top, width, rowHeight)) {
            const string value = node->data.value;
            chooseSelector(value);
            return;
        }
    }
    if (scrollable) {
        const float footerY = y + listHeight;
        const bool up = ui.button(9600, x + 4, footerY + 2, 48, 26, "↑", ButtonStyle::Outline);
        const bool down = ui.button(9601, x + width - 52, footerY + 2, 48, 26, "↓", ButtonStyle::Outline);
        ui.text(x + width / 2, footerY + 15,
                to_string(formDropdownScroll + 1) + "–" + to_string(formDropdownScroll + rows) +
                " / " + to_string(count), FontRegular, 13, Palette::Muted, Align::Center);
        if (acceptInput && (up || down)) {
            formDropdownScroll = clamp(formDropdownScroll + (down ? rows : -rows), 0, count - rows);
            formDropdownCursor = formDropdownScroll;
        }
    }
    ui.frame(x, y, width, height, 1, Palette::Ink);
}

void RailwayApp::runConfirm() {
    if (confirmAction == ConfirmAction::RemoveStation) {
        StationNode* station = stations.findStationByID(formStation);
        if (!station) {
            setNotice("Không tìm thấy ga cần xóa.", true);
        } else if (trains.hasMaintenanceForStation(formStation)) {
            setNotice("Hãy mở lại các lịch bảo trì liên quan trước khi xóa ga.", true);
        } else if (trains.retireStation(formStation, stations)) {
            saveAll();
            refresh();
            setNotice("Đã xóa ga " + to_string(formStation) + ".");
        } else {
            setNotice("Ga này là ga đầu hoặc ga cuối của một chuyến tàu.", true);
        }
    } else if (confirmAction == ConfirmAction::RemoveTrain) {
        const string code = selectedTrain;
        if (trains.removeTrain(code)) {
            trains.resolveConflictAndScheduleSiding(&stations);
            saveAll();
            refresh();
            selectedTrain = model.trainCount() ? model.train(0).code : "";
            setNotice("Đã bãi bỏ chuyến " + code + " và cập nhật điều phối.");
        } else {
            setNotice("Không tìm thấy tàu " + code + ".", true);
        }
    } else if (confirmAction == ConfirmAction::RemoveStop) {
        if (trains.removeStopSchedule(formTrain, formStation)) {
            trains.resolveConflictAndScheduleSiding(&stations);
            saveAll();
            refresh();
            setNotice("Đã bãi bỏ điểm dừng và cập nhật điều phối.");
        } else {
            setNotice("Ga đầu và ga cuối phải được giữ trong hành trình.", true);
        }
    } else if (confirmAction == ConfirmAction::RemoveCarriage) {
        if (trains.removeCarriage(formTrain, formCarriageNo)) {
            saveAll();
            refresh();
            setNotice("Đã xóa toa " + to_string(formCarriageNo) + ".");
        } else {
            setNotice("Không tìm thấy toa cần xóa.", true);
        }
    } else if (confirmAction == ConfirmAction::ReopenWindow && confirmWindow >= 0 &&
               confirmWindow < model.windowCount()) {
        const SimWindow w = model.window(confirmWindow);
        string error;
        if (changeMaintenance(true, resources[w.type], w.first, w.second, w.start, w.end, error)) {
            setNotice("Đã mở lại " + w.label + " và cập nhật điều phối.");
        } else {
            setNotice(error, true);
        }
    }
    closeForm();
}

void RailwayApp::submitForm() {
    formError.clear();
    switch (formKind) {
    case FormKind::Epoch: {
        int day;
        if (!Calendar::parseDate(formValues[0], day)) {
            formError = "Ngày không hợp lệ. Nhập DD/MM/YYYY.";
            return;
        }
        const int old = Calendar::epochDay;
        Calendar::epochDay = day;
        if (!saveAll()) {
            Calendar::epochDay = old;
            formError = "Không lưu được ngày mốc.";
            return;
        }
        setNotice("Đã dời toàn bộ lịch theo ngày mốc mới.");
        break;
    }
    case FormKind::AddStation: {
        int id = 0;
        int tracks = 0;
        double km = 0.0;
        if (!parseInteger(formValues[0], id) || !parseReal(formValues[2], km) || !parseInteger(formValues[3], tracks)) {
            formError = "ID, lý trình và số ray phải là số.";
            return;
        }
        if (!stations.addStation(id, trim(formValues[1]), km, tracks)) {
            formError = "ID đã tồn tại, hoặc tên, lý trình, số ray không hợp lệ.";
            return;
        }
        saveAll();
        refresh();
        setNotice("Đã thêm ga " + trim(formValues[1]) + ".");
        break;
    }
    case FormKind::EditStation: {
        int tracks = 0;
        double km = 0.0;
        StationNode* station = stations.findStationByID(formStation);
        if (!station || !parseReal(formValues[1], km) || !parseInteger(formValues[2], tracks)) {
            formError = "Lý trình và số ray phải là số.";
            return;
        }
        const bool kmUnchanged = km == station->getKmMarker();
        const bool routeSafe = !trains.hasStationStop(formStation) || kmUnchanged;
        const bool maintenanceSafe = kmUnchanged ||
            !trains.hasMaintenanceBlockForStation(formStation);
        if (!routeSafe || !maintenanceSafe || trains.hasTrackAbove(formStation, tracks) ||
            trains.hasMaintenanceTrackAbove(formStation, tracks) ||
            !stations.updateStation(formStation, trim(formValues[0]), km, tracks)) {
            formError = "Tên, lý trình hoặc số ray vi phạm ràng buộc tuyến và bảo trì.";
            return;
        }
        trains.resolveConflictAndScheduleSiding(&stations);
        saveAll();
        refresh();
        setNotice("Đã cập nhật ga " + to_string(formStation) + ".");
        break;
    }
    case FormKind::AddTrain: {
        const string code = trim(formValues[0]);
        const int direction = Train::inferDirectionFromCode(code);
        if (direction < 0) {
            formError = "Mã tàu phải kết thúc bằng chữ số (lẻ đi Nam, chẵn đi Bắc).";
            return;
        }
        const int priority = formChoiceB == 0 ? -1 : formChoiceB;
        if (!trains.addTrain(code, direction, priority)) {
            formError = "Mã tàu đã tồn tại hoặc không hợp lệ.";
            return;
        }
        saveAll();
        refresh();
        selectedTrain = code;
        setNotice("Đã thêm tàu " + code + ".");
        break;
    }
    case FormKind::EditTrain: {
        const int direction = Train::inferDirectionFromCode(formTrain);
        const int priority = formChoiceB == 0 ? -1 : formChoiceB;
        if (!trains.updateTrain(formTrain, direction, priority, &stations)) {
            formError = "Mã tàu, thứ tự ga hoặc cấp ưu tiên không hợp lệ.";
            return;
        }
        trains.resolveConflictAndScheduleSiding(&stations);
        saveAll();
        refresh();
        selectedTrain = formTrain;
        setNotice("Đã cập nhật tàu " + formTrain + ".");
        break;
    }
    case FormKind::AddCarriage: {
        int number = 0;
        const string code = trim(formValues[0]);
        if (!trains.findTrainByCode(code)) { formError = "Không tìm thấy tàu " + code + "."; return; }
        if (!parseInteger(formValues[1], number)) { formError = "Số toa phải là số nguyên."; return; }
        if (!trains.addCarriageToTrain(code, number, trim(formValues[2]))) {
            formError = "Số toa đã tồn tại hoặc loại toa còn trống.";
            return;
        }
        saveAll();
        refresh();
        setNotice("Đã gán toa " + to_string(number) + " vào tàu " + code + ".");
        break;
    }
    case FormKind::EditCarriage: {
        if (!trains.updateCarriage(formTrain, formCarriageNo, trim(formValues[0]))) {
            formError = "Loại toa không được để trống.";
            return;
        }
        saveAll();
        refresh();
        setNotice("Đã cập nhật toa " + to_string(formCarriageNo) + ".");
        break;
    }
    case FormKind::AddStop: {
        int station = 0;
        int arrival = 0;
        int departure = 0;
        const string code = trim(formValues[0]);
        if (!parseInteger(formValues[1], station)) { formError = "Hãy chọn ga dừng."; return; }
        if (!parseTime(formValues[2], arrival) || !parseTime(formValues[3], departure)) {
            formError = "Nhập DD/MM/YYYY HH:mm từ ngày " + Calendar::date(Calendar::epochDay) + ".";
            return;
        }
        if (!trains.addStopScheduleToTrain(code, station, arrival, departure, 1, &stations)) {
            formError = "Tàu hoặc ga không tồn tại, giờ sai thứ tự, ga bị trùng hoặc sai hướng tuyến.";
            return;
        }
        saveAll();
        refresh();
        setNotice("Đã thêm điểm dừng và kiểm tra xung đột.");
        break;
    }
    case FormKind::EditStop: {
        int arrival = 0;
        int departure = 0;
        if (!parseTime(formValues[0], arrival) || !parseTime(formValues[1], departure)) {
            formError = "Nhập DD/MM/YYYY HH:mm từ ngày " + Calendar::date(Calendar::epochDay) + ".";
            return;
        }
        if (!trains.updateStopSchedule(formTrain, formStation, arrival, departure, formTrack, &stations)) {
            formError = "Giờ nằm ngoài khoảng cho phép hoặc số ray không hợp lệ.";
            return;
        }
        trains.resolveConflictAndScheduleSiding(&stations);
        saveAll();
        refresh();
        setNotice("Đã điều chỉnh lịch dừng và chạy lại điều phối.");
        break;
    }
    case FormKind::CloseResource: {
        int first = 0;
        int second = 0;
        int start = 0;
        int end = 0;
        if (!parseInteger(formValues[0], first) || ((formChoiceA == 1 || formChoiceA == 2) && !parseInteger(formValues[1], second))) {
            formError = formChoiceA == 2 ? "Hãy chọn ga và nhập số ray." :
                        formChoiceA == 1 ? "Hãy chọn hai ga liền kề." : "Hãy chọn ga.";
            return;
        }
        if (!parseTime(formValues[2], start) || !parseTime(formValues[3], end)) {
            formError = "Nhập DD/MM/YYYY HH:mm từ ngày " + Calendar::date(Calendar::epochDay) + ".";
            return;
        }
        if (!changeMaintenance(false, resources[formChoiceA], first, second, start, end, formError)) return;
        setNotice("Đã lưu lịch bảo trì và cập nhật điều phối.");
        break;
    }
    case FormKind::ReportDelay: {
        int station = 0;
        int minutes = 0;
        const string code = trim(formValues[0]);
        if (!parseInteger(formValues[1], station) || !parseInteger(formValues[2], minutes)) {
            formError = "Hãy chọn ga bắt đầu trễ và nhập số phút trễ.";
            return;
        }
        if (!trains.applyDelayAndReschedule(code, station, minutes, &stations)) {
            formError = "Không tìm thấy tàu " + code + " hoặc ga không nằm trong lịch.";
            return;
        }
        saveAll();
        refresh();
        setNotice("Đã cộng " + to_string(minutes) + " phút trễ cho tàu " + code + " và tái lập lịch.");
        break;
    }
    case FormKind::Confirm:
        runConfirm();
        return;
    case FormKind::Dataset:
    case FormKind::None:
        return;
    }
    closeForm();
}

void RailwayApp::drawForm() {
    if (formKind == FormKind::Dataset) { drawDatasetPicker(); return; }
    struct FieldDef {
        const char* label;
        string hint;
    };

    string title;
    string subtitle;
    string submit = "Lưu";
    FieldDef defs[4];
    int fields = 0;
    float height = 360.0f;
    bool hasChoiceA = false;
    bool hasChoiceB = false;

    switch (formKind) {
    case FormKind::Epoch:
        title = "Ngày mốc của lịch chạy";
        subtitle = "Đổi mốc sẽ dời tất cả chuyến tàu và lịch bảo trì cùng số ngày.";
        defs[0] = {"Ngày bắt đầu", "DD/MM/YYYY"};
        fields = 1;
        height = 300;
        break;
    case FormKind::AddStation:
        title = "Thêm ga mới";
        subtitle = "Ga được đặt lên bản đồ theo lý trình";
        submit = "Thêm ga";
        defs[0] = {"ID ga", "VD: 119"};
        defs[1] = {"Tên ga", "VD: Tháp Chàm"};
        defs[2] = {"Lý trình (km)", "VD: 1408"};
        defs[3] = {"Số ray", "1 = ga xép"};
        fields = 4;
        break;
    case FormKind::EditStation:
        title = "Sửa thông tin ga";
        subtitle = "Ga " + to_string(formStation) + " · " + model.nameOf(formStation);
        submit = "Lưu thay đổi";
        defs[0] = {"Tên ga", "VD: Tháp Chàm"};
        defs[1] = {"Lý trình (km)", "VD: 1408"};
        defs[2] = {"Số ray", "1 = ga xép"};
        fields = 3;
        height = 380.0f;
        break;
    case FormKind::AddTrain:
        title = "Thêm đoàn tàu";
        subtitle = "Số lẻ Bắc → Nam, số chẵn Nam → Bắc";
        submit = "Thêm tàu";
        defs[0] = {"Mã tàu", "VD: SE5"};
        fields = 1;
        hasChoiceA = hasChoiceB = true;
        height = 390.0f;
        break;
    case FormKind::EditTrain:
        title = "Sửa đoàn tàu " + formTrain;
        subtitle = "Hướng chạy cố định theo số cuối của mã tàu";
        submit = "Lưu thay đổi";
        hasChoiceA = hasChoiceB = true;
        height = 330.0f;
        break;
    case FormKind::AddCarriage:
        title = "Gán toa xe";
        submit = "Gán toa";
        defs[0] = {"Tàu", "Chọn tàu"};
        defs[1] = {"Số toa", "VD: 3"};
        defs[2] = {"Loại toa", "VD: GiuongNam"};
        fields = 3;
        break;
    case FormKind::EditCarriage:
        title = "Sửa toa xe";
        subtitle = "Tàu " + formTrain + " · Toa " + to_string(formCarriageNo);
        submit = "Lưu loại toa";
        defs[0] = {"Loại toa", "VD: NgoiMem hoặc GiuongNam"};
        fields = 1;
        height = 300.0f;
        break;
    case FormKind::AddStop:
        title = "Thêm điểm dừng";
        subtitle = "Điểm dừng mới được thêm vào cuối hành trình";
        submit = "Thêm và kiểm tra xung đột";
        defs[0] = {"Tàu", "Chọn tàu"};
        defs[1] = {"ID ga", "Chọn ga"};
        defs[2] = {"Giờ đến", Calendar::date(Calendar::epochDay + 1) + " 01:00"};
        defs[3] = {"Giờ đi", Calendar::date(Calendar::epochDay + 1) + " 01:10"};
        fields = 4;
        break;
    case FormKind::CloseResource:
        title = "Thêm lịch bảo trì";
        subtitle = formChoiceA == 3 ? "Cho phép thông qua và dừng kỹ thuật, tạm ngừng đón trả khách." : "Tàu sẽ được điều phối tránh khoảng thời gian này.";
        submit = "Lưu và điều phối lại";
        defs[0] = {formChoiceA == 1 ? "Ga đầu khu gian (ID)" : "ID ga", "Chọn ga"};
        defs[1] = {formChoiceA == 1 ? "Ga kế tiếp (ID)" : "Số ray", formChoiceA == 1 ? "Chọn ga kế tiếp" : "VD: 2"};
        defs[2] = {"Bắt đầu", Calendar::date(Calendar::epochDay + 1) + " 02:00"};
        defs[3] = {"Kết thúc", Calendar::date(Calendar::epochDay + 1) + " 04:00"};
        fields = 4;
        hasChoiceA = true;
        height = 420.0f;
        break;
    case FormKind::ReportDelay:
        title = "Báo tàu trễ";
        subtitle = "Các ga phía sau được dời giờ và tái lập lịch";
        submit = "Báo trễ";
        defs[0] = {"Tàu", "Chọn tàu"};
        defs[1] = {"ID ga bắt đầu trễ", "Chọn ga"};
        defs[2] = {"Số phút trễ", "VD: 30"};
        fields = 3;
        break;
    case FormKind::EditStop:
        title = formPass ? "Khôi phục điểm dừng" : "Điều chỉnh lịch dự kiến";
        subtitle = "Tàu " + formTrain + " tại ga " + model.nameOf(formStation);
        submit = formPass ? "Khôi phục và điều phối" : "Lưu và điều phối";
        {
            const SimStation* station = model.findStation(formStation);
            const int rows = station ? (min(station->tracks, 12) + 1) / 2 : 1;
            height = 442.0f + rows * 46.0f;
        }
        break;
    case FormKind::Confirm:
        title = "Xác nhận";
        submit = "Đồng ý";
        height = 230.0f;
        break;
    case FormKind::Dataset:
    case FormKind::None:
        return;
    }

    ui.rect(0.0f, 0.0f, DESIGN_W, DESIGN_H, sf::Color(20, 23, 26, 140));
    const float panelW = 560.0f;
    const float panelX = (DESIGN_W - panelW) / 2.0f;
    const float panelY = (DESIGN_H - height) / 2.0f;
    ui.rect(panelX, panelY, panelW, height, Palette::White);
    const float bodyX = panelX + 32.0f;
    const float bodyW = panelW - 64.0f;
    float y = panelY + 44.0f;
    ui.text(bodyX, y, title, FontCondBold, 32.0f, Palette::Ink);
    y += 28.0f;
    if (!subtitle.empty()) {
        ui.text(bodyX, y, subtitle, FontRegular, 15.0f, Palette::Muted);
        y += 18.0f;
    }
    ui.rect(bodyX, y, bodyW, 2.0f, Palette::Ink);
    y += 16.0f;

    const float gap = 16.0f;
    const float colW = (bodyW - gap) / 2.0f;
    int focusable = fields;
    const bool selectorWasOpen = formDropdown >= 0;
    float selectorX = 0.0f, selectorY = 0.0f, selectorWidth = 0.0f;
    if (selectorWasOpen) ui.setInputEnabled(false);

    if (formKind == FormKind::Confirm) {
        ui.textFit(bodyX, y + 16.0f, confirmText, FontRegular, 15.0f, Palette::Ink, bodyW);
    } else if (formKind == FormKind::EditStop) {
        focusable = 2;
        string readonlyTrain = formTrain;
        string readonlyStation = to_string(formStation) + " · " + model.nameOf(formStation);
        ui.text(bodyX, y + 8.0f, "Tàu", FontSemi, 15.0f, Palette::Ink);
        ui.text(bodyX + colW + gap, y + 8.0f, "Ga dừng", FontSemi, 15.0f, Palette::Ink);
        ui.field(FIELD_BASE + 8, bodyX, y + 20.0f, colW, 44.0f, readonlyTrain, "", FontRegular, 15.0f, true);
        ui.field(FIELD_BASE + 9, bodyX + colW + gap, y + 20.0f, colW, 44.0f, readonlyStation, "", FontRegular, 15.0f, true);
        y += 76.0f;
        ui.text(bodyX, y + 8.0f, "Giờ đến", FontSemi, 15.0f, Palette::Ink);
        ui.text(bodyX + colW + gap, y + 8.0f, "Giờ đi", FontSemi, 15.0f, Palette::Ink);
        ui.field(FIELD_BASE, bodyX, y + 20.0f, colW, 60.0f, formValues[0], "", FontCondSemi, 25.0f);
        ui.field(FIELD_BASE + 1, bodyX + colW + gap, y + 20.0f, colW, 60.0f, formValues[1], "", FontCondSemi, 25.0f);
        y += 92.0f;

        const SimTrain* train = nullptr;
        for (int i = 0; i < model.trainCount(); ++i) {
            if (model.train(i).code == formTrain) train = &model.train(i);
        }
        string hint;
        if (train) {
            for (int s = 0; s < train->stopCount; ++s) {
                if (train->stops[s].stationID != formStation) continue;
                if (s > 0) {
                    hint = "Từ " + formatMinute(train->stops[s - 1].plannedDeparture) + " (rời " + model.nameOf(train->stops[s - 1].stationID) + ")";
                }
                if (s + 1 < train->stopCount) {
                    hint += string(hint.empty() ? "Đến " : " đến ") + formatMinute(train->stops[s + 1].plannedArrival) +
                            " (đến " + model.nameOf(train->stops[s + 1].stationID) + ")";
                }
            }
        }
        ui.textFit(bodyX, y, hint + ".", FontRegular, 14.0f, Palette::Muted, bodyW);
        y += 18.0f;
        ui.text(bodyX, y, "Định dạng DD/MM/YYYY HH:mm", FontRegular, 14.0f, Palette::Muted);
        y += 26.0f;

        ui.text(bodyX, y, "Ray sử dụng tại " + model.nameOf(formStation), FontSemi, 15.0f, Palette::Ink);
        y += 14.0f;
        const SimStation* station = model.findStation(formStation);
        const int tracks = station ? min(station->tracks, 12) : 1;
        int typedArrival = 0;
        int typedDeparture = 0;
        const bool timesOk = parseTime(formValues[0], typedArrival) && parseTime(formValues[1], typedDeparture);
        const float cellH = 40.0f;
        for (int r = 1; r <= tracks; ++r) {
            const int index = r - 1;
            const float cx = bodyX + (index % 2) * (colW + gap);
            const float cy = y + (index / 2) * (cellH + 6.0f);
            string occupant = "Trống";
            bool busy = false;
            if (timesOk) {
                for (int t = 0; t < model.trainCount() && !busy; ++t) {
                    const SimTrain& other = model.train(t);
                    if (other.code == formTrain) continue;
                    for (int s = 0; s < other.stopCount; ++s) {
                        const SimStop& stop = other.stops[s];
                        if (stop.stationID == formStation && stop.track == r &&
                            stop.arrival <= typedDeparture && stop.departure >= typedArrival) {
                            occupant = other.code + " " + formatMinute(stop.arrival).substr(11) + " – " + formatMinute(stop.departure).substr(11);
                            busy = true;
                            break;
                        }
                    }
                }
            }
            const bool selected = formTrack == r;
            const bool over = ui.hovered(cx, cy, colW, cellH);
            const float amount = ui.anim(9300 + r, over ? 1.0f : 0.0f);
            if (over) ui.markHand();
            if (ui.clicked(cx, cy, colW, cellH)) formTrack = r;
            sf::Color tint = Palette::Hover;
            tint.a = static_cast<uint8_t>(255.0f * amount);
            ui.rect(cx, cy, colW, cellH, selected ? Palette::Ink : tint);
            ui.frame(cx, cy, colW, cellH, 1.0f, selected ? Palette::Ink : Palette::Rule);
            const sf::Color ink = selected ? Palette::White : Palette::Ink;
            ui.text(cx + 10.0f, cy + cellH / 2.0f, "R" + to_string(r) + (r == 1 ? " chính" : " phụ"), FontSemi, 15.0f, ink);
            ui.textFit(cx + 78.0f, cy + cellH / 2.0f, occupant, FontRegular, 14.0f,
                       selected ? Palette::White : (busy ? Palette::Amber : Palette::Muted), colW - 86.0f);
        }
        y += ((tracks + 1) / 2) * (cellH + 6.0f) + 2.0f;
        ui.text(bodyX, y + 6.0f, "Khi lưu, hệ thống chạy lại điều phối toàn tuyến và ghi vào trains.txt.", FontRegular, 14.0f, Palette::Muted);
    } else {
        if (formKind == FormKind::CloseResource) {
            const char* const labels[4] = {"Phong tỏa ga", "Khu gian", "Ray", "Ngừng đón khách"};
            for (int i = 0; i < 4; ++i) {
                if (ui.button(9400 + i, bodyX + i * 116.0f, y, i == 3 ? 148.f : 116.f, 44.0f, labels[i], ButtonStyle::Segment, formChoiceA == i) &&
                    formChoiceA != i) {
                    formChoiceA = i;
                    formValues[1].clear();
                    formError.clear();
                    if (ui.focused() == FIELD_BASE + 1) ui.clearFocus();
                }
            }
            defs[0].label = formChoiceA == 1 ? "Ga đầu khu gian (ID)" : "ID ga";
            defs[1] = {formChoiceA == 1 ? "Ga kế tiếp (ID)" : "Số ray", formChoiceA == 1 ? "Chọn ga kế tiếp" : "VD: 2"};
            y += 60.0f;
        }
        const bool singleStation = formKind == FormKind::CloseResource && (formChoiceA == 0 || formChoiceA == 3);
        for (int i = 0; i < fields; ++i) {
            if (singleStation && i == 1) continue;
            const bool wide = formKind == FormKind::AddTrain || (formKind == FormKind::AddCarriage && i == 2) ||
                              (formKind == FormKind::ReportDelay && i == 2) || (singleStation && i == 0);
            const float cx = wide ? bodyX : bodyX + (i % 2) * (colW + gap);
            const float cw = wide ? bodyW : colW;
            ui.text(cx, y + 8.0f, defs[i].label, FontSemi, 15.0f, Palette::Ink);
            if (isSelector(i)) {
                const float fy = y + 20.0f;
                const bool hovered = ui.hovered(cx, fy, cw, 44.0f);
                if (!selectorWasOpen && (ui.clicked(cx, fy, cw, 44.0f) ||
                    (ui.focused() == FIELD_BASE + i && ui.keyEnter()))) {
                    openSelector(i);
                    ui.setInputEnabled(false);
                }
                const bool active = ui.focused() == FIELD_BASE + i;
                ui.rect(cx, fy, cw, 44.0f, hovered ? Palette::Ground : Palette::White);
                ui.frame(cx, fy, cw, 44.0f, active ? 2.0f : 1.0f, active ? Palette::Blue : Palette::Ink);
                const string label = selectorLabel(i);
                ui.textFit(cx + 10, fy + 22, label.empty() ? defs[i].hint : label,
                           FontRegular, 15.0f, label.empty() ? Palette::Muted : Palette::Ink, cw - 44);
                const float arrowX = cx + cw - 19, arrowY = fy + 22;
                const float direction = formDropdown == i ? -1.0f : 1.0f;
                ui.line(arrowX - 5, arrowY - 2 * direction, arrowX, arrowY + 3 * direction, 1.5f, Palette::Ink);
                ui.line(arrowX, arrowY + 3 * direction, arrowX + 5, arrowY - 2 * direction, 1.5f, Palette::Ink);
                if (hovered) ui.markHand();
                if (formDropdown == i) {
                    selectorX = cx;
                    selectorY = fy + 44.0f;
                    selectorWidth = cw;
                }
            } else {
                ui.field(FIELD_BASE + i, cx, y + 20.0f, cw, 44.0f, formValues[i], defs[i].hint);
            }
            if (wide || i % 2 == 1 || i == fields - 1) y += 78.0f;
        }
        if (hasChoiceA && (formKind == FormKind::AddTrain || formKind == FormKind::EditTrain)) {
            ui.text(bodyX, y + 2.0f, "Hướng chạy", FontSemi, 15.0f, Palette::Ink);
            const string code = formKind == FormKind::AddTrain ? trim(formValues[0]) : formTrain;
            const int direction = Train::inferDirectionFromCode(code);
            const string label = direction < 0 ? "Nhập mã kết thúc bằng số" :
                direction == 1 ? "Bắc → Nam (số lẻ)" : "Nam → Bắc (số chẵn)";
            ui.rect(bodyX, y + 14.0f, bodyW, 44.0f, Palette::Ground);
            ui.frame(bodyX, y + 14.0f, bodyW, 44.0f, 1.0f, Palette::Rule);
            ui.text(bodyX + 10.0f, y + 36.0f, label, FontSemi, 15.0f,
                    direction < 0 ? Palette::Muted : Palette::Ink);
            y += 70.0f;
        }
        if (hasChoiceB) {
            ui.text(bodyX, y + 2.0f, "Cấp ưu tiên", FontSemi, 15.0f, Palette::Ink);
            const char* const labels[4] = {"Theo mã tàu", "P1", "P2", "P3"};
            float bx = bodyX;
            for (int i = 0; i < 4; ++i) {
                const float bw = i == 0 ? 120.0f : 56.0f;
                if (ui.button(9420 + i, bx, y + 14.0f, bw, 44.0f, labels[i], ButtonStyle::Segment, formChoiceB == i)) formChoiceB = i;
                bx += bw;
            }
        }
    }

    if (formDropdown < 0 && ui.keyTab() && focusable > 0) {
        int current = ui.focused() - FIELD_BASE;
        current = (current + 1) % focusable;
        if (formKind == FormKind::CloseResource && current == 1 && (formChoiceA == 0 || formChoiceA == 3)) current = 2;
        ui.focus(FIELD_BASE + current);
    }

    const float buttonY = panelY + height - 72.0f;
    if (!formError.empty()) {
        ui.textFit(bodyX, buttonY - 16.0f, formError, FontSemi, 14.0f, Palette::Red, bodyW);
    }
    float submitW = bodyW - 124.0f;
    float submitX = bodyX;
    if (formKind == FormKind::EditStation) {
        if (ui.button(9502, bodyX, buttonY, 140.0f, 48.0f, "Xóa ga", ButtonStyle::Danger)) {
            confirmAction = ConfirmAction::RemoveStation;
            confirmText = "Xóa ga " + model.nameOf(formStation) + "? Tàu mất điểm tránh và sẽ được điều phối lại.";
            openForm(FormKind::Confirm);
            ui.clearFocus();
            return;
        }
        submitX += 152.0f;
        submitW -= 152.0f;
    } else if (formKind == FormKind::EditCarriage) {
        if (ui.button(9502, bodyX, buttonY, 140.0f, 48.0f, "Xóa toa", ButtonStyle::Danger)) {
            confirmAction = ConfirmAction::RemoveCarriage;
            confirmText = "Xóa toa " + to_string(formCarriageNo) + " của tàu " + formTrain + "?";
            formKind = FormKind::Confirm;
            formError.clear();
            ui.clearFocus();
            return;
        }
        submitX += 152.0f;
        submitW -= 152.0f;
    } else if (formKind == FormKind::EditStop) {
        if (!formPass && ui.button(9502, bodyX, buttonY, 140.0f, 48.0f, "Bỏ đón khách", ButtonStyle::Danger)) {
            confirmAction = ConfirmAction::RemoveStop;
            confirmText = formTrain + " sẽ qua " + model.nameOf(formStation) + " và chỉ dừng khi cần điều phối. Tiếp tục?";
            formKind = FormKind::Confirm;
            formError.clear();
            ui.clearFocus();
            return;
        }
        submitX += 152.0f;
        submitW -= 152.0f;
    }
    const bool submitted = ui.button(9500, submitX, buttonY, submitW, 48.0f, submit, ButtonStyle::Solid);
    const bool cancelled = ui.button(9501, bodyX + bodyW - 112.0f, buttonY, 112.0f, 48.0f, "Hủy", ButtonStyle::OutlineInk);
    if (formDropdown >= 0) {
        ui.setInputEnabled(true);
        drawSelectorList(selectorX, selectorY, selectorWidth, selectorWasOpen);
        return;
    }
    if (cancelled || ui.keyEscape()) {
        closeForm();
    } else if (submitted || ui.keyEnter()) {
        submitForm();
    }
}

// ==================== VÒNG LẶP ====================
bool RailwayApp::frame(sf::RenderTarget& target, float dt) {
    ui.beginFrame(target, dt);
    target.clear(Palette::Ground);

    const bool modal = formKind != FormKind::None;
    ui.setInputEnabled(!modal);
    simulation.update(ui, model);
    drawHeader();
    switch (screen) {
    case AppScreen::Stations: drawStations(); break;
    case AppScreen::Trains: drawTrains(); break;
    case AppScreen::Maintenance: drawMaintenance(); break;
    case AppScreen::Map:
        if (simulation.drawScreen(ui, map, model)) screen = AppScreen::Chart;
        break;
    case AppScreen::Chart: drawChart(); break;
    }
    ui.setInputEnabled(true);
    // Chờ khung hình tiếp theo để cú nhấp mở biểu mẫu không kích hoạt nút bên trong.
    if (modal && formKind != FormKind::None) drawForm();
    drawNotice();
    ui.endFrame();
    return running;
}

string GuiMenu::runGUIMenu(StationList& stationList, TrainList& trainList, const string& scheduleDirectory) {
    sf::ContextSettings settings;
    settings.stencilBits = 8;
    settings.antiAliasingLevel = 8;
    sf::RenderWindow window(sf::VideoMode({1360u, 768u}), toSf("Điều hành Đường sắt Tuyến đơn"),
                            sf::Style::Default, sf::State::Windowed, settings);
    window.setFramerateLimit(60);

    RailwayApp* app = new RailwayApp(stationList, trainList, scheduleDirectory);
    app->init();

    const optional<sf::Cursor> arrow = sf::Cursor::createFromSystem(sf::Cursor::Type::Arrow);
    const optional<sf::Cursor> hand = sf::Cursor::createFromSystem(sf::Cursor::Type::Hand);
    bool showingHand = false;

    sf::Clock clock;
    bool keepRunning = true;
    while (window.isOpen() && keepRunning) {
        while (const optional<sf::Event> event = window.pollEvent()) {
            if (event->is<sf::Event::Closed>()) keepRunning = false;
            if (const auto* resized = event->getIf<sf::Event::Resized>()) {
                window.setView(sf::View(sf::FloatRect({0.0f, 0.0f},
                    {static_cast<float>(resized->size.x), static_cast<float>(resized->size.y)})));
            }
            app->handleEvent(*event);
        }
        app->setMouse(sf::Mouse::getPosition(window));
        if (!app->frame(window, clock.restart().asSeconds())) keepRunning = false;
        window.display();

        if (arrow && hand && app->wantsHand() != showingHand) {
            showingHand = app->wantsHand();
            window.setMouseCursor(showingHand ? *hand : *arrow);
        }
    }
    window.close();
    const string activeDirectory = app->activeScheduleDirectory();
    delete app;
    return activeDirectory;
}
