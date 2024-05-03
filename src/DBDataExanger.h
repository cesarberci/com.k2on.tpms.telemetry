/*
 * BDDataExanger.h
 *
 *  Created on: 6 de dez de 2021
 *      Author: cesar
 */

#ifndef DBDATAEXANGER_H_
#define DBDATAEXANGER_H_

#include <mariadb/mysql.h>
#include <string>
#include <map>
#include <vector>
#include <nlohmann/json.hpp>

class LogData{
public:
	int tire_position;
	int trailer_position;
	std::string time_stamp;
	int sensor;
	int temp;
	int pressure;
	int status_byte;
};

class DBDataExanger {
public:
	virtual ~DBDataExanger();
	DBDataExanger(std::string db);
	std::string getQueryResult(std::string query);
	std::vector<std::vector<std::string>> getQueryResultVector(std::string query);
	int getQueryResultInt(std::string query);
	nlohmann::json getQueryResultJson(std::string query);
	void sendQuery(std::string query);
	std::map<std::string, std::string> getLogById(int id);
	nlohmann::json getLastLogDataJsonArray();
	std::string getDeviceId();
	int getMaxId();
	int getSyncTime();
	int getTireCount();
private:	
	MYSQL *con;
};

#endif /* DBDATAEXANGER_H_ */
