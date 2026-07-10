/**
 * @file TireInfoSync.cpp
 * @brief Implementação da sincronização bidirecional de TireInfo (Fase 2b — RF07).
 *
 * @author César Daltoé Berci
 * @date 2026-07-10
 */

#include "TireInfoSync.h"
#include "DBDataExanger.h"
#include "TelemetrySender.h"

#include <iostream>
#include <sstream>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
#include <nlohmann/json.hpp>

using json = nlohmann::json;

// ---------------------------------------------------------------------------
// Construtor / Destrutor
// ---------------------------------------------------------------------------

TireInfoSync::TireInfoSync(DBDataExanger& db, src::TelemetrySender* sender,
                           std::string deviceId, int publishIntervalSec)
    : m_db(db)
    , m_sender(sender)
    , m_deviceId(std::move(deviceId))
    , m_publishIntervalSec(publishIntervalSec)
{
}

TireInfoSync::~TireInfoSync()
{
    stop();
}

// ---------------------------------------------------------------------------
// Ciclo de vida
// ---------------------------------------------------------------------------

void TireInfoSync::start()
{
    if (m_running.load()) {
        return;
    }
    m_running.store(true);
    m_publishThread = std::thread(&TireInfoSync::periodicPublishLoop, this);
    m_subscriberThread = std::thread(&TireInfoSync::subscriberLoop, this);
}

void TireInfoSync::stop()
{
    if (!m_running.load()) {
        return;
    }
    m_running.store(false);
    if (m_publishThread.joinable()) {
        m_publishThread.join();
    }
    if (m_subscriberThread.joinable()) {
        m_subscriberThread.join();
    }
}

// ---------------------------------------------------------------------------
// Thread periódica: publica TireInfo JOIN Tires a cada 5 min
// ---------------------------------------------------------------------------

void TireInfoSync::periodicPublishLoop()
{
    std::cout << "[TireInfoSync] Thread de publicação periódica iniciada (intervalo: "
              << m_publishIntervalSec << "s)" << std::endl;

    // Publica imediatamente na primeira execução
    std::string payload = buildPeriodicPayload();
    if (!payload.empty() && payload != "[]") {
        std::string topic = buildTopic("tireinfo");
        m_sender->sendRaw(topic, payload, [](int result, const std::string& msg) {
            if (result != 0) {
                std::cerr << "[TireInfoSync] Erro ao publicar tireinfo periódico" << std::endl;
            }
        });
        std::cout << "[TireInfoSync] Publicado em " << topic << ": " << payload << std::endl;
    }

    while (m_running.load()) {
        // Sleep em incrementos para responder rapidamente ao stop()
        for (int i = 0; i < m_publishIntervalSec && m_running.load(); ++i) {
            sleep(1);
        }
        if (!m_running.load()) break;

        try {
            payload = buildPeriodicPayload();
            if (!payload.empty() && payload != "[]") {
                std::string topic = buildTopic("tireinfo");
                m_sender->sendRaw(topic, payload, [](int result, const std::string& msg) {
                    if (result != 0) {
                        std::cerr << "[TireInfoSync] Erro ao publicar tireinfo periódico" << std::endl;
                    }
                });
                std::cout << "[TireInfoSync] Publicado em " << topic << ": " << payload << std::endl;
            } else {
                std::cout << "[TireInfoSync] Nenhum pneu com sensor para publicar" << std::endl;
            }
        } catch (const std::exception& e) {
            std::cerr << "[TireInfoSync] Erro na publicação periódica: " << e.what() << std::endl;
        }
    }

    std::cout << "[TireInfoSync] Thread de publicação periódica finalizada" << std::endl;
}

std::string TireInfoSync::buildPeriodicPayload() const
{
    // SCHEMA §10.3: JOIN TireInfo × Tires WHERE Sensor IS NOT NULL
    // Exclui naturalmente a linha-template 'DEFAULT' (não corresponde a nenhum Tires.ID)
    // e pneus sem sensor atribuído.
    std::string query =
        "SELECT t.Sensor AS Sensor, ti.Manufacturer AS Manufacturer, "
        "ti.Model AS Model, ti.Operator AS Operator, "
        "ti.GeneralCondition AS GeneralCondition, ti.MountDate AS MountDate "
        "FROM TireInfo ti "
        "INNER JOIN Tires t ON t.ID = ti.ID "
        "WHERE t.Sensor IS NOT NULL;";

    auto results = m_db.getQueryResultVector(query);

    // A primeira linha de getQueryResultVector é o cabeçalho
    if (results.size() <= 1) {
        return "[]";
    }

    json jArray = json::array();
    for (size_t i = 1; i < results.size(); ++i) {
        const auto& row = results[i];
        if (row.size() < 6) continue;

        // Sensor deve ser inteiro válido
        int sensor = 0;
        try {
            sensor = std::stoi(row[0]);
        } catch (...) {
            continue; // Sensor inválido — pula
        }
        if (sensor <= 0) continue;

        json entry;
        entry["Sensor"] = sensor;
        entry["Manufacturer"] = row[1] == "NULL" ? "" : row[1];
        entry["Model"] = row[2] == "NULL" ? "" : row[2];
        entry["Operator"] = row[3] == "NULL" ? "" : row[3];
        entry["GeneralCondition"] = row[4] == "NULL" ? "" : row[4];
        entry["MountDate"] = row[5] == "NULL" ? "" : row[5];
        jArray.push_back(entry);
    }

    return jArray.dump();
}

// ---------------------------------------------------------------------------
// Thread subscriber: assina CDI/{DeviceID}/tireinfo/set
// ---------------------------------------------------------------------------

void TireInfoSync::subscriberLoop()
{
    std::cout << "[TireInfoSync] Thread subscriber iniciada" << std::endl;

    while (m_running.load()) {
        // Obter credenciais do broker do banco Config
        std::string server, username, password;
        try {
            auto creds = m_db.getQueryResultVector(
                "SELECT Server, Username, Password FROM Config WHERE ID = 0;");
            if (creds.size() > 1 && creds[1].size() >= 3) {
                server = creds[1][0];
                username = creds[1][1];
                password = creds[1][2];
            }
        } catch (const std::exception& e) {
            std::cerr << "[TireInfoSync] Erro ao obter credenciais: " << e.what() << std::endl;
        }

        if (server.empty()) {
            std::cerr << "[TireInfoSync] Servidor MQTT não configurado — tentando novamente em "
                      << kSubscriberRestartDelaySec << "s" << std::endl;
            for (int i = 0; i < kSubscriberRestartDelaySec && m_running.load(); ++i) sleep(1);
            continue;
        }

        std::string topic = buildTopic("tireinfo/set");

        // Construir comando mosquitto_sub
        // -C 1: processa apenas 1 mensagem por execução (loop externo reinicia)
        // -W 60: timeout de 60s se nenhuma mensagem chegar
        std::ostringstream cmd;
        cmd << "mosquitto_sub"
            << " -h " << server
            << " -p 1883"
            << " -u " << username
            << " -P " << password
            << " -t " << topic
            << " -C 1"
            << " -W 60"
            << " 2>/dev/null";

        std::cout << "[TireInfoSync] Aguardando mensagens em " << topic << std::endl;

        // Executar mosquitto_sub e capturar output
        FILE* pipe = popen(cmd.str().c_str(), "r");
        if (!pipe) {
            std::cerr << "[TireInfoSync] Falha ao iniciar mosquitto_sub — tentando novamente em "
                      << kSubscriberRestartDelaySec << "s" << std::endl;
            for (int i = 0; i < kSubscriberRestartDelaySec && m_running.load(); ++i) sleep(1);
            continue;
        }

        // Ler a mensagem recebida
        std::string message;
        char buffer[4096];
        while (m_running.load()) {
            size_t bytesRead = fread(buffer, 1, sizeof(buffer), pipe);
            if (bytesRead > 0) {
                message.append(buffer, bytesRead);
            }
            if (feof(pipe) || ferror(pipe)) {
                break;
            }
        }

        int exitStatus = pclose(pipe);

        if (!m_running.load()) {
            break; // stop() foi chamado
        }

        if (exitStatus != 0 || message.empty()) {
            // Timeout ou erro — reinicia o subscriber
            if (exitStatus != 0 && exitStatus != 27) { // 27 = timeout do mosquitto_sub
                std::cerr << "[TireInfoSync] mosquitto_sub terminou com erro (status="
                          << exitStatus << ")" << std::endl;
            }
            continue;
        }

        // Processar a mensagem recebida
        try {
            processSetMessage(message);
        } catch (const std::exception& e) {
            std::cerr << "[TireInfoSync] Erro ao processar mensagem: " << e.what() << std::endl;
        }
    }

    std::cout << "[TireInfoSync] Thread subscriber finalizada" << std::endl;
}

// ---------------------------------------------------------------------------
// Processamento de mensagens "set"
// ---------------------------------------------------------------------------

void TireInfoSync::processSetMessage(const std::string& payload)
{
    std::cout << "[TireInfoSync] Mensagem set recebida: " << payload << std::endl;

    json data;
    try {
        data = json::parse(payload);
    } catch (const json::parse_error& e) {
        std::cerr << "[TireInfoSync] JSON inválido: " << e.what() << std::endl;
        return;
    }

    // Validar action
    std::string action = data.value("action", "");
    if (action != "upsert") {
        std::cerr << "[TireInfoSync] Action desconhecida: " << action << std::endl;
        return;
    }

    // Validar Sensor (inteiro > 0)
    if (!data.contains("Sensor") || !data["Sensor"].is_number_integer()) {
        std::cerr << "[TireInfoSync] Sensor inválido ou ausente" << std::endl;
        return;
    }
    int sensorId = data["Sensor"].get<int>();
    if (sensorId <= 0) {
        std::cerr << "[TireInfoSync] Sensor <= 0: " << sensorId << std::endl;
        return;
    }

    // Extrair campos (truncar em 50)
    std::string manufacturer = truncate(data.value("Manufacturer", ""), kTireInfoFieldMaxLen);
    std::string model = truncate(data.value("Model", ""), kTireInfoFieldMaxLen);
    std::string operatorName = truncate(data.value("Operator", ""), kTireInfoFieldMaxLen);
    std::string generalCondition = truncate(data.value("GeneralCondition", ""), kTireInfoFieldMaxLen);
    std::string mountDate = data.value("MountDate", "");

    // Aplicar upsert
    bool success = applyUpsert(sensorId, manufacturer, model, operatorName,
                               generalCondition, mountDate);

    // Publicar resposta
    if (success) {
        publishResponse(sensorId, true);
        std::cout << "[TireInfoSync] Upsert aplicado para sensor " << sensorId
                  << " — response: ok" << std::endl;
    } else {
        publishResponse(sensorId, false, "unknown sensor");
        std::cout << "[TireInfoSync] Sensor " << sensorId
                  << " não encontrado em Tires — response: error" << std::endl;
    }
}

bool TireInfoSync::applyUpsert(int sensorId, const std::string& manufacturer,
                                const std::string& model, const std::string& operatorName,
                                const std::string& generalCondition,
                                const std::string& mountDate)
{
    // Resolver Tires.ID a partir de Sensor
    std::string query = "SELECT ID FROM Tires WHERE Sensor = " + std::to_string(sensorId) + " LIMIT 1;";
    auto results = m_db.getQueryResultVector(query);

    // A primeira linha é o cabeçalho; se só há cabeçalho, sensor não existe
    if (results.size() <= 1) {
        return false;
    }

    std::string tireId = results[1][0];
    if (tireId == "NULL" || tireId.empty()) {
        return false;
    }

    // Escapar aspas simples nos valores para evitar SQL injection
    auto escape = [](const std::string& s) -> std::string {
        std::string out;
        out.reserve(s.size() + 4);
        for (char c : s) {
            if (c == '\'') out += "''";
            else out += c;
        }
        return out;
    };

    // INSERT ... ON DUPLICATE KEY UPDATE em TireInfo
    std::ostringstream sql;
    sql << "INSERT INTO TireInfo (ID, Manufacturer, Model, Operator, GeneralCondition, MountDate) "
        << "VALUES ('" << escape(tireId) << "', "
        << "'" << escape(manufacturer) << "', "
        << "'" << escape(model) << "', "
        << "'" << escape(operatorName) << "', "
        << "'" << escape(generalCondition) << "', "
        << (mountDate.empty() ? "NULL" : "'" + escape(mountDate) + "'")
        << ") ON DUPLICATE KEY UPDATE "
        << "Manufacturer = VALUES(Manufacturer), "
        << "Model = VALUES(Model), "
        << "Operator = VALUES(Operator), "
        << "GeneralCondition = VALUES(GeneralCondition), "
        << "MountDate = VALUES(MountDate);";

    try {
        m_db.sendQuery(sql.str());
        return true;
    } catch (const std::exception& e) {
        std::cerr << "[TireInfoSync] Erro ao aplicar upsert: " << e.what() << std::endl;
        return false;
    }
}

// ---------------------------------------------------------------------------
// Publicação de resposta
// ---------------------------------------------------------------------------

void TireInfoSync::publishResponse(int sensorId, bool ok, const std::string& errorMsg)
{
    json response;
    response["Sensor"] = sensorId;
    if (ok) {
        response["status"] = "ok";
    } else {
        response["status"] = "error";
        response["error"] = errorMsg;
    }

    std::string topic = buildTopic("tireinfo/response");
    m_sender->sendRaw(topic, response.dump(), [](int result, const std::string& msg) {
        if (result != 0) {
            std::cerr << "[TireInfoSync] Erro ao publicar response" << std::endl;
        }
    });
}

// ---------------------------------------------------------------------------
// Utilitários
// ---------------------------------------------------------------------------

std::string TireInfoSync::truncate(const std::string& str, size_t maxLen)
{
    if (str.size() <= maxLen) {
        return str;
    }
    return str.substr(0, maxLen);
}

std::string TireInfoSync::buildTopic(const std::string& suffix) const
{
    return "CDI/" + m_deviceId + "/" + suffix;
}