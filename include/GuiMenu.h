#pragma once

#include "GraphicalSimulationEngine.h"
#include "MapData.h"
#include "TrainList.h"
#include "UiKit.h"

#include <SFML/Graphics.hpp>
#include <string>

class StationList;

enum class AppScreen { Stations, Trains, Maintenance, Map, Chart };

enum class FormKind {
    None, AddStation, EditStation, AddTrain, EditTrain, AddCarriage, EditCarriage,
    AddStop, EditStop, CloseResource, ReportDelay, Epoch, Confirm, Dataset
};

enum class ConfirmAction {
    None, RemoveStation, RemoveTrain, RemoveCarriage, RemoveStop, ReopenWindow
};

class RailwayApp {
public:
    RailwayApp(StationList& stationList, TrainList& trainList,
               const std::string& scheduleDirectory = "data");

    void init();
    void handleEvent(const sf::Event& event) { ui.feed(event); }
    void setMouse(sf::Vector2i pixel) { ui.setMouse(pixel); }
    bool wantsHand() const { return ui.wantsHand(); }
    const std::string& activeScheduleDirectory() const { return scheduleDirectory; }

    // Vẽ và xử lý một khung hình; trả về false khi người dùng thoát.
    bool frame(sf::RenderTarget& target, float dt);

    void showScreen(AppScreen next) { screen = next; }
    void selectTrain(const std::string& code) { selectedTrain = code; }
    void openForm(FormKind kind);
    void openEditStation(int stationID);
    void openEditTrain(const std::string& code);
    void openEditCarriage(const std::string& code, int carriageNo);
    void openEditStop(const std::string& code, int stationID);

private:
    StationList& stations;
    TrainList& trains;
    std::string scheduleDirectory;
    TrainList baseline;
    Ui::Canvas ui;
    MapData map;
    SimModel model;
    GraphicalSimulationEngine simulation;

    AppScreen screen;
    bool running;
    std::string notice;
    bool noticeIsError;
    float noticeTime;

    std::string stationSearch;
    std::string trainSearch;
    std::string stopSearch;
    std::string selectedTrain;
    int stationScroll;
    int trainScroll;
    int windowScroll;

    FormKind formKind;
    std::string formValues[5];
    int formChoiceA;
    int formChoiceB;
    int formTrack;
    bool formPass = false;
    int formStation;
    int formCarriageNo;
    std::string formTrain;
    std::string formError;
    struct FormOption {
        std::string value;
        std::string label;
    };
    LinkedList<FormOption> formOptions;
    int formDropdown = -1;
    int formDropdownScroll = 0;
    int formDropdownCursor = 0;
    std::string confirmText;
    ConfirmAction confirmAction;
    int confirmWindow;

    void refresh();
    void setNotice(const std::string& text, bool isError = false);
    bool saveAll();

    void scanConflicts();
    bool reloadData(const std::string& directory);
    void drawDatasetPicker();
    bool changeMaintenance(bool opening, const std::string& resource, int first, int second,
                           int start, int end, std::string& error);

    void drawHeader();
    void drawStations();
    void drawTrains();
    void drawMaintenance();
    void drawChart();
    void drawLog(float x, float y, float width);
    void drawNotice();

    void closeForm();
    void drawForm();
    bool isSelector(int field) const;
    std::string selectorLabel(int field) const;
    void openSelector(int field);
    void closeSelector();
    void chooseSelector(const std::string& value);
    void drawSelectorList(float x, float y, float width, bool acceptInput);
    void submitForm();
    void runConfirm();
};

class GuiMenu {
public:
    static std::string runGUIMenu(StationList& stationList, TrainList& trainList,
                           const std::string& scheduleDirectory = "data");
};
