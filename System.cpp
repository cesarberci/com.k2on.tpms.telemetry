//============================================================================
// Name        : System.cpp
// Author      : Cesar Daltoe Berci
// Version     : 2.0.0
// Copyright   : K2on®
// Description : Telemetry control system
//============================================================================

#include "System.h"

#include <iostream>
#include <unistd.h>
#include <sstream>
#include <map>
#include <thread>
#include <queue>
#include <mutex>
#include <spdlog/spdlog.h>
#include <chrono>

#include "src/DBDataExanger.h"
#include "src/TelemetrySender.h"
#include "src/TireInfoSync.h"
#include <memory>

using namespace std;
using namespace src;

typedef enum
{
    NO_ALARM = 0,
    DANGER_AREA = 1,
    WARN_AREA = 2,
    SAFE = 3,
    UNKNOWN = 4
} AlarmType;

std::queue<std::string> messageStack;
mutex mtx;
int safe_area;
int danger_area;
int warn_area;

void showContent(void)
{
    cout << "****  TELEMETRY  ****" << endl;
    cout << "Copyright: K2On®" << endl;
    cout << "Author: Cesar Daltoe Berci" << endl;
    cout << "Version: 2.0.0";
    cout << completeVersion << endl
         << endl
         << endl;
    exit(0);
}

void send_callback(int result, std::string message)
{
    if (result != 0)
    {
        lock_guard<mutex> lock(mtx);
        messageStack.push(message);
    }
}

int main(int argc, char *argv[])
{
    if (argc == 2)
        showContent();

    spdlog::info("Starting Telemetry System");

    auto db_tpms = std::make_unique<DBDataExanger>("TPMS");
    auto db_localtag = std::make_unique<DBDataExanger>("LOCALTAG");

    int safe_area = db_localtag->getQueryResultInt("SELECT int_value FROM Config WHERE key_name = 'safe_area'");
    int danger_area = db_localtag->getQueryResultInt("SELECT int_value FROM Config WHERE key_name = 'danger_area'");
    int warn_area = db_localtag->getQueryResultInt("SELECT int_value FROM Config WHERE key_name = 'warn_area'");

    TelemetrySender sender;

    // RF07: Sincronização bidirecional de TireInfo via MQTT
    std::string deviceId = db_tpms->getDeviceId();
    spdlog::info("Device ID: {}", deviceId);

    auto tireInfoSync = std::make_unique<TireInfoSync>(
        *db_tpms, &sender, deviceId, 300);
    tireInfoSync->start();
    spdlog::info("TireInfoSync iniciado (publicação periódica + subscriber)");

    int sync_time = db_tpms->getSyncTime();
    spdlog::info("Synchronization period defined for: {} seconds", sync_time);

    int n_tires = db_tpms->getTireCount();
    int last_log_id = db_tpms->getMaxId();
    uint8_t tpms_online = 1;

    int last_alarm_id = db_localtag->getQueryResultInt("SELECT MAX(alarm_id) FROM Alarms");

    auto cycle_start = std::chrono::steady_clock::now();
    auto last_message_time = std::chrono::steady_clock::now();

    spdlog::info("Initial values: Local tag last id: {} TPMS last id: {}, # tires: {}", last_alarm_id, last_log_id, n_tires);

    while (true)
    {
        auto current_time = std::chrono::steady_clock::now();

        // TPMS
        nlohmann::json data;
        int current_log_id = db_tpms->getMaxId();
        bool new_tpms_data = (current_log_id - last_log_id) >= ((sync_time == 0) ? 1 : n_tires);
        if (new_tpms_data)
        {
            data = db_tpms->getQueryResultJson("SELECT TireID, TrailerPosition, TimeStamp, SensorID, Temperature, Pressure, StatusByte FROM Log WHERE ID > " + to_string(last_log_id));
            spdlog::info("New TPMS data available. Last log id: {}, Current log id: {}", last_log_id, current_log_id);
            last_log_id = current_log_id;
            tpms_online = 1;
        }
        else
        {
            data = nlohmann::json::array();
            tpms_online = 0;
        }

        // LocalTag
        nlohmann::json alarm_data;
        int current_alarm_id = db_localtag->getQueryResultInt("SELECT MAX(alarm_id) FROM Alarms");
        if (current_alarm_id - last_alarm_id > 0)
        {
            nlohmann::json raw_data = db_localtag->getQueryResultJson("SELECT tag_id, distance, `timestamp`, tag_type FROM Alarms WHERE alarm_id > " + to_string(last_alarm_id));
            alarm_data = nlohmann::json::array();

            for (const auto &row : raw_data)
            {
                nlohmann::json jRow = nlohmann::json::array();

                int distance = std::stoi(row[1].get<std::string>()); // Extrair a distância do JSON
                AlarmType alarmType = UNKNOWN;

                if (distance <= safe_area)                
                    alarmType = NO_ALARM;                
                else if (distance <= danger_area)                
                    alarmType = DANGER_AREA;                
                else if (distance <= warn_area)               
                    alarmType = WARN_AREA;
                else
                    alarmType = SAFE;
                
                jRow.push_back(row[0]);                      // tag_id
                jRow.push_back(row[1]);                      // distance
                jRow.push_back(row[2]);                      // timestamp
                jRow.push_back(row[3]);                      // tag_type
                jRow.push_back(static_cast<int>(alarmType)); // Adicionar o estado do alarme

                alarm_data.push_back(jRow);
            }

            spdlog::info("New Alarm data available. Last id: {}, current id: {}", last_alarm_id, current_alarm_id);
            last_alarm_id = current_alarm_id;
        }
        else
        {
            alarm_data = nlohmann::json::array();
        }

        int localtag_online = db_localtag->getQueryResultInt("SELECT int_value FROM Config WHERE key_name = 'online'");

        nlohmann::json message;
        message["tdt"] = data;            // tpms data
        message["adt"] = alarm_data;      // alarm data
        message["sct"] = sync_time;       // sync time
        message["tst"] = tpms_online;     // tpms state
        message["lst"] = localtag_online; // localtag state

        if (message["tdt"].size() > 0 || message["adt"].size() > 0 || std::chrono::duration_cast<std::chrono::minutes>(current_time - last_message_time) > std::chrono::minutes(5))
        {
            spdlog::info("larms_id: {} tpms id: {}", last_alarm_id, last_log_id);
            spdlog::info("Message: {}", message.dump());
            sender.send("tel_data", message.dump(), send_callback);
            last_message_time = current_time;
        }

        int new_n_tires = db_tpms->getTireCount();
        if (new_n_tires != n_tires)
        {
            n_tires = new_n_tires;
            spdlog::warn("⚠ Number of tires re-defined for: {}", n_tires);
        }

        int new_sync_time = db_tpms->getSyncTime();
        if (new_sync_time != sync_time)
        {
            sync_time = new_sync_time;
            spdlog::warn("⚠ Synchronization period re-defined for: {} seconds", sync_time);
        }

        int time_to_wait_ms = (sync_time > 0) ? sync_time * 1000 : 1000;

        while (std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - cycle_start).count() <= time_to_wait_ms)
        {
            if (!messageStack.empty())
            {
                lock_guard<mutex> lock(mtx);
                std::string message = messageStack.front();
                messageStack.pop();
                spdlog::error("☠ Error sending message: {}", message);
            }
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }

        cycle_start = std::chrono::steady_clock::now();
    }

    // Cleanup: para threads do TireInfoSync antes de sair (RAII unique_ptr
    // cuida do DB, mas threads precisam de stop() explícito)
    tireInfoSync->stop();
    return 0;
}
