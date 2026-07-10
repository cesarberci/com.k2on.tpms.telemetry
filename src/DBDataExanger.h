/*
 * DBDataExanger.h
 *
 *  Created on: 6 de dez de 2021
 *      Author: cesar
 *  Modernized: 10 de jul de 2026 — RAII, const-correctness, noexcept, [[nodiscard]]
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

/**
 * @class DBDataExanger
 * @brief Acesso ao banco de dados local do CDI (MariaDB/MySQL).
 *
 * RAII: construtor abre conexão, destrutor fecha.
 * Não copiável (gerencia recurso MYSQL*).
 */
class DBDataExanger {
public:
	virtual ~DBDataExanger();
	explicit DBDataExanger(const std::string& db);

	// Não copiável
	DBDataExanger(const DBDataExanger&) = delete;
	DBDataExanger& operator=(const DBDataExanger&) = delete;

	[[nodiscard]] std::string getQueryResult(const std::string& query) const;
	[[nodiscard]] std::vector<std::vector<std::string>> getQueryResultVector(const std::string& query) const;
	[[nodiscard]] int getQueryResultInt(const std::string& query) const;
	[[nodiscard]] nlohmann::json getQueryResultJson(const std::string& query) const;
	void sendQuery(const std::string& query);
	[[nodiscard]] std::map<std::string, std::string> getLogById(int id) const;
	[[nodiscard]] nlohmann::json getLastLogDataJsonArray() const;
	[[nodiscard]] std::string getDeviceId() const;
	[[nodiscard]] int getMaxId() const;
	[[nodiscard]] int getSyncTime() const;
	[[nodiscard]] int getTireCount() const;

private:
	MYSQL* m_con;
};

#endif /* DBDATAEXANGER_H_ */
