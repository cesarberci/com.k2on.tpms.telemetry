/*
 * DBDataExanger.cpp
 *
 *  Created on: 6 de dez de 2021
 *      Author: cesar
 *  Modernized: 10 de jul de 2026 — RAII, exceptions, const-correctness, null-safe
 */
#include "DBDataExanger.h"

#include <cstdio>
#include <sstream>
#include <stdexcept>

namespace {
void finish_with_error(MYSQL* con) {
    const char* err = mysql_error(con);
    fprintf(stderr, "[DBDataExanger] MySQL error: %s\n", err);
    mysql_close(con);
    throw std::runtime_error(err ? err : "Unknown MySQL error");
}
} // anonymous namespace

void DBDataExanger::sendQuery(const std::string& query) {
    if (mysql_query(m_con, query.c_str()))
        finish_with_error(m_con);
}

DBDataExanger::DBDataExanger(const std::string& db)
    : m_con(mysql_init(nullptr))
{
    if (m_con == nullptr)
        throw std::runtime_error("mysql_init() returned NULL");

    if (mysql_real_connect(m_con, "localhost", "root", "k2on2020",
                           nullptr, 0, nullptr, 0) == nullptr)
        finish_with_error(m_con);

    if (mysql_query(m_con, ("USE " + db).c_str()))
        finish_with_error(m_con);
}

DBDataExanger::~DBDataExanger() {
    if (m_con) {
        mysql_close(m_con);
        m_con = nullptr;
    }
}

std::string DBDataExanger::getQueryResult(const std::string& query) const {
    if (mysql_query(m_con, query.c_str()))
        finish_with_error(m_con);
    MYSQL_RES* result = mysql_store_result(m_con);
    if (result == nullptr)
        finish_with_error(m_con);

    int num_fields = mysql_num_fields(result);
    MYSQL_ROW row;
    std::stringstream ss;
    while ((row = mysql_fetch_row(result))) {
        for (int i = 0; i < num_fields; i++)
            ss << (row[i] ? row[i] : "NULL") << "\n";
    }
    mysql_free_result(result);
    return ss.str();
}

std::vector<std::vector<std::string>> DBDataExanger::getQueryResultVector(
        const std::string& query) const {
    if (mysql_query(m_con, query.c_str()))
        finish_with_error(m_con);
    MYSQL_RES* result = mysql_store_result(m_con);
    if (result == nullptr)
        finish_with_error(m_con);

    int num_fields = mysql_num_fields(result);
    MYSQL_ROW row;
    std::vector<std::vector<std::string>> allRows;

    while ((row = mysql_fetch_row(result))) {
        std::vector<std::string> currentRow;
        currentRow.reserve(static_cast<size_t>(num_fields));
        for (int i = 0; i < num_fields; i++) {
            currentRow.push_back(row[i] ? row[i] : "NULL");
        }
        allRows.push_back(std::move(currentRow));
    }
    mysql_free_result(result);
    return allRows;
}

int DBDataExanger::getQueryResultInt(const std::string& query) const {
    std::string queryResult = getQueryResult(query);
    try {
        return std::stoi(queryResult);
    } catch (const std::invalid_argument&) {
        return 0;
    } catch (const std::out_of_range&) {
        return 0;
    }
}

nlohmann::json DBDataExanger::getQueryResultJson(const std::string& query) const {
    auto results = getQueryResultVector(query);
    nlohmann::json jArray = nlohmann::json::array();

    for (const auto& row : results) {
        nlohmann::json jRow = nlohmann::json::array();
        for (const auto& col : row)
            jRow.push_back(col);
        jArray.push_back(std::move(jRow));
    }

    return jArray;
}

int DBDataExanger::getMaxId() const {
    std::string queryResult = getQueryResult("SELECT MAX(ID) as maxID FROM Log;");
    try {
        return std::stoi(queryResult);
    } catch (const std::invalid_argument&) {
        return 0;
    } catch (const std::out_of_range&) {
        return 0;
    }
}

std::map<std::string, std::string> DBDataExanger::getLogById(int id) const {
    std::string queryResult = getQueryResult(
            "SELECT * FROM Log WHERE ID=" + std::to_string(id) + ";");

    std::map<std::string, std::string> logData;
    std::istringstream ss(queryResult);
    std::string token;

    std::getline(ss, token, '\n');  logData["ID"] = token;
    std::getline(ss, token, '\n');  logData["TimeStamp"] = token;
    std::getline(ss, token, '\n');  logData["TrailerPosition"] = token;
    std::getline(ss, token, '\n');  logData["TireID"] = token;
    std::getline(ss, token, '\n');  logData["SensorID"] = token;
    std::getline(ss, token, '\n');  logData["Temperature"] = token;
    std::getline(ss, token, '\n');  logData["Pressure"] = token;
    std::getline(ss, token, '\n');  logData["StatusByte"] = token;

    return logData;
}

std::string DBDataExanger::getDeviceId() const {
    std::string queryResult = getQueryResult("SELECT DeviceID FROM Config LIMIT 1;");
    return queryResult.substr(0, queryResult.size() - 1);
}

int DBDataExanger::getSyncTime() const {
    try {
        std::string queryResult = getQueryResult(
                "SELECT `sync_time` FROM `Config` WHERE `ID` = 0;");
        return std::stoi(queryResult);
    } catch (const std::exception&) {
        return 300;
    }
}

int DBDataExanger::getTireCount() const {
    try {
        std::string queryResult = getQueryResult("SELECT COUNT(*) FROM Tires;");
        return std::stoi(queryResult);
    } catch (const std::exception&) {
        return 0;
    }
}

nlohmann::json DBDataExanger::getLastLogDataJsonArray() const {
    std::string query =
        "SELECT"
        "  T.Tire AS tire_position,"
        "  T.TrailerPosition AS trailer_position,"
        "  L.TimeStamp AS time_stamp,"
        "  L.SensorID AS sensor,"
        "  L.Temperature AS temp,"
        "  L.Pressure AS pressure,"
        "  L.StatusByte AS status_byte"
        " FROM Tires T"
        " LEFT JOIN ("
        "   SELECT Log.*"
        "   FROM Log"
        "   INNER JOIN ("
        "     SELECT TireID, TrailerPosition, MAX(TimeStamp) AS MaxTimeStamp"
        "     FROM Log"
        "     GROUP BY TireID, TrailerPosition"
        "   ) AS LatestLog"
        "   ON Log.TireID = LatestLog.TireID"
        "   AND Log.TrailerPosition = LatestLog.TrailerPosition"
        "   AND Log.TimeStamp = LatestLog.MaxTimeStamp"
        " ) AS L ON T.Tire = L.TireID AND T.TrailerPosition = L.TrailerPosition;";

    auto results = getQueryResultVector(query);
    nlohmann::json jArray = nlohmann::json::array();

    for (const auto& fields : results) {
        if (fields.size() == 7) {
            nlohmann::json jSubArray = nlohmann::json::array({
                !fields[0].empty() && fields[0] != "NULL" ? std::stoi(fields[0]) : 0,
                !fields[1].empty() && fields[1] != "NULL" ? std::stoi(fields[1]) : 0,
                fields[2],
                !fields[3].empty() && fields[3] != "NULL" ? std::stoi(fields[3]) : 0,
                !fields[4].empty() && fields[4] != "NULL" ? std::stoi(fields[4]) : 0,
                !fields[5].empty() && fields[5] != "NULL" ? std::stoi(fields[5]) : 0,
                !fields[6].empty() && fields[6] != "NULL" ? std::stoi(fields[6]) : 0
            });
            jArray.push_back(std::move(jSubArray));
        }
    }

    return jArray;
}
