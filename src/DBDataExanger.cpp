/*
 * BDDataExanger.cpp
 *
 *  Created on: 6 de dez de 2021
 *      Author: cesar
 */
#include "DBDataExanger.h"

#include <stdio.h>
#include <stdlib.h>
#include <sstream>

void finish_with_error(MYSQL *con) {
    fprintf(stderr, "%s\n", mysql_error(con));
    mysql_close(con);
    throw std::runtime_error(mysql_error(con));  // Use exceções em vez de exit
}

void DBDataExanger::sendQuery(std::string query) {
    if (mysql_query(con, query.c_str()))
        finish_with_error(con);
}

DBDataExanger::DBDataExanger(std::string db) {
    con = mysql_init(NULL);
    if (con == NULL || mysql_real_connect(con, "localhost", "root", "k2on2020", NULL, 0, NULL, 0) == NULL)
        finish_with_error(con);
    if (mysql_query(con, ("USE " + db).c_str()))
        finish_with_error(con);
}

DBDataExanger::~DBDataExanger() {
    if (con) {
        mysql_close(con);  // Feche a conexão no destrutor
    }
}

std::string DBDataExanger::getQueryResult(std::string query) {
    if (mysql_query(con, query.c_str()))
        finish_with_error(con);
    MYSQL_RES *result = mysql_store_result(con);
    if (result == NULL)
        finish_with_error(con);
    int num_fields = mysql_num_fields(result);
    MYSQL_ROW row;
    std::stringstream ss;
    while ((row = mysql_fetch_row(result))) {
        for (int i = 0; i < num_fields; i++)
            ss << (row[i] ? row[i] : "NULL") << "\n";  // Corrigir valor NULL
    }
    mysql_free_result(result);  // Libere a memória do resultado
    return ss.str();
}

std::vector<std::vector<std::string>> DBDataExanger::getQueryResultVector(std::string query) {
    if (mysql_query(con, query.c_str()))
        finish_with_error(con);
    MYSQL_RES *result = mysql_store_result(con);
    if (result == NULL)
        finish_with_error(con);
    int num_fields = mysql_num_fields(result);
    MYSQL_ROW row;
    std::vector<std::vector<std::string>> allRows;

    while ((row = mysql_fetch_row(result))) {
        std::vector<std::string> currentRow;
        for (int i = 0; i < num_fields; i++) {
            currentRow.push_back(row[i] ? row[i] : "NULL");
        }
        allRows.push_back(currentRow);
    }
    mysql_free_result(result);  // Libere a memória do resultado
    return allRows;
}

int DBDataExanger::getQueryResultInt(std::string query) {
    std::string queryResult = getQueryResult(query);
    try {
        return std::stoi(queryResult);
    } catch (const std::invalid_argument& e) {
        return 0;  // Retornar um valor padrão ou tratar a exceção
    } catch (const std::out_of_range& e) {
        return 0;  // Retornar um valor padrão ou tratar a exceção
    }
}

nlohmann::json DBDataExanger::getQueryResultJson(std::string query) {
    std::vector<std::vector<std::string>> results = getQueryResultVector(query);
    nlohmann::json jArray = nlohmann::json::array();

    for (const auto& row : results) {
        nlohmann::json jRow = nlohmann::json::array();
        for (const auto& col : row)
            jRow.push_back(col);
        jArray.push_back(jRow);
    }

    return jArray;
}

int DBDataExanger::getMaxId() {
    std::string queryResult = getQueryResult("SELECT MAX(ID) as maxID FROM Log;");
    try {
        return std::stoi(queryResult);
    } catch (const std::invalid_argument& e) {
        return 0;  // Retornar um valor padrão ou tratar a exceção
    } catch (const std::out_of_range& e) {
        return 0;  // Retornar um valor padrão ou tratar a exceção
    }
}

std::map<std::string, std::string> DBDataExanger::getLogById(int id) {
    std::string queryResult = getQueryResult("SELECT * FROM Log WHERE ID=" + std::to_string(id) + ";");

    std::map<std::string, std::string> logData;
    std::istringstream ss(queryResult);
    std::string token;

    std::getline(ss, token, '\n');  // ID
    logData["ID"] = token;

    std::getline(ss, token, '\n');  // TimeStamp
    logData["TimeStamp"] = token;

    std::getline(ss, token, '\n');  // TrailerPosition
    logData["TrailerPosition"] = token;

    std::getline(ss, token, '\n');  // TireID
    logData["TireID"] = token;

    std::getline(ss, token, '\n');  // SensorID
    logData["SensorID"] = token;

    std::getline(ss, token, '\n');  // Temperature
    logData["Temperature"] = token;

    std::getline(ss, token, '\n');  // Pressure
    logData["Pressure"] = token;

    std::getline(ss, token, '\n');  // StatusByte
    logData["StatusByte"] = token;

    return logData;
}

std::string DBDataExanger::getDeviceId() {
    std::string queryResult = getQueryResult("SELECT DeviceID FROM Config LIMIT 1;");
    return queryResult.substr(0, queryResult.size() - 1); // Remove a nova linha do final
}

int DBDataExanger::getSyncTime() {
    try {
        std::string queryResult = getQueryResult("SELECT `sync_time` FROM `Config` WHERE `ID` = 0;");
        return std::stoi(queryResult);
    } catch (const std::invalid_argument& e) {
        return 300;  // Retornar um valor padrão ou tratar a exceção
    } catch (const std::out_of_range& e) {
        return 300;  // Retornar um valor padrão ou tratar a exceção
    }
}

int DBDataExanger::getTireCount() {
    try {
        std::string queryResult = getQueryResult("SELECT COUNT(*) FROM Tires;");
        return std::stoi(queryResult);
    } catch (const std::invalid_argument& e) {
        return 0;  // Retornar um valor padrão ou tratar a exceção
    } catch (const std::out_of_range& e) {
        return 0;  // Retornar um valor padrão ou tratar a exceção
    }
}

nlohmann::json DBDataExanger::getLastLogDataJsonArray() {
    std::string query = "SELECT\
                T.Tire AS tire_position,\
                T.TrailerPosition AS trailer_position,\
                L.TimeStamp AS time_stamp,\
                L.SensorID AS sensor,\
                L.Temperature AS temp,\
                L.Pressure AS pressure,\
                L.StatusByte AS status_byte\
            FROM\
                Tires T\
            LEFT JOIN (\
                SELECT\
                    Log.*\
                FROM\
                    Log\
                INNER JOIN (\
                    SELECT\
                        TireID,\
                        TrailerPosition,\
                        MAX(TimeStamp) AS MaxTimeStamp\
                    FROM\
                        Log\
                    GROUP BY\
                        TireID,\
                        TrailerPosition\
                ) AS LatestLog ON Log.TireID = LatestLog.TireID\
                AND Log.TrailerPosition = LatestLog.TrailerPosition\
                AND Log.TimeStamp = LatestLog.MaxTimeStamp\
            ) AS L ON T.Tire = L.TireID AND T.TrailerPosition = L.TrailerPosition;";

    std::vector<std::vector<std::string>> results = getQueryResultVector(query);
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
            jArray.push_back(jSubArray);
        }
    }

    return jArray;
}
