/**
 * @file TireInfoSync.h
 * @brief Sincronização bidirecional de TireInfo entre CDI e Server via MQTT.
 *
 * Feature: tires-metadata (Fase 2b — RF07)
 *
 * Responsabilidades:
 * 1. Thread periódica (5 min): publica JOIN TireInfo × Tires (Sensor IS NOT NULL)
 *    em CDI/{DeviceID}/tireinfo (QoS 0, sem retained).
 * 2. Subscriber: assina CDI/{DeviceID}/tireinfo/set (QoS 1), ao receber "upsert"
 *    resolve Tires.Sensor → Tires.ID, aplica INSERT ... ON DUPLICATE KEY UPDATE
 *    em TireInfo (truncando em 50 chars) e publica response ok/error.
 *
 * Design:
 * - TireInfoSync é uma classe RAII que gerencia suas próprias threads.
 * - Usa DBDataExanger (injeção via referência) para acesso ao banco local TPMS.
 * - Usa TelemetrySender para publicar mensagens MQTT.
 * - Thread do subscriber é isolada — falha não derruba a telemetria principal.
 * - Restart=always do systemd garante recuperação em caso de crash.
 *
 * @author César Daltoé Berci
 * @date 2026-07-10
 */

#ifndef TIREINFOSYNC_H_
#define TIREINFOSYNC_H_

#include <atomic>
#include <string>
#include <thread>
#include <mutex>
#include <vector>
#include <functional>

// Forward declarations para evitar acoplamento desnecessário no header
class DBDataExanger;
namespace src { class TelemetrySender; }

/**
 * @class TireInfoSync
 * @brief Gerencia sincronização bidirecional de TireInfo via MQTT.
 *
 * RAII: construtor inicia threads, destrutor para e join.
 * Não copiável nem movível (gerencia threads e estado atômico).
 */
class TireInfoSync final {
public:
    /**
     * @brief Construtor — injeta dependências.
     * @param db Referência ao DBDataExanger para acesso ao banco TPMS local.
     * @param sender Ponteiro para TelemetrySender para publicação MQTT.
     * @param deviceId ID do dispositivo CDI (de Config.DeviceID).
     * @param publishIntervalSec Intervalo de publicação periódica (default 300s = 5min).
     */
    TireInfoSync(DBDataExanger& db, src::TelemetrySender* sender,
                 std::string deviceId, int publishIntervalSec = 300);

    /**
     * @brief Destrutor — para threads e aguarda join (RAII).
     */
    ~TireInfoSync();

    // Não copiável nem movível — gerencia threads
    TireInfoSync(const TireInfoSync&) = delete;
    TireInfoSync& operator=(const TireInfoSync&) = delete;
    TireInfoSync(TireInfoSync&&) = delete;
    TireInfoSync& operator=(TireInfoSync&&) = delete;

    /**
     * @brief Inicia as threads de publicação periódica e subscriber.
     */
    void start();

    /**
     * @brief Sinaliza parada e aguarda threads terminarem.
     */
    void stop();

    /**
     * @brief Verifica se as threads estão ativas.
     */
    [[nodiscard]] bool isRunning() const { return m_running.load(); }

private:
    /**
     * @brief Thread periódica: publica TireInfo JOIN Tires a cada 5 min.
     */
    void periodicPublishLoop();

    /**
     * @brief Coleta e monta o payload JSON do JOIN TireInfo × Tires.
     * @return JSON array string com sensores que têm Sensor IS NOT NULL.
     */
    [[nodiscard]] std::string buildPeriodicPayload() const;

    /**
     * @brief Thread subscriber: assina CDI/{DeviceID}/tireinfo/set via mosquitto_sub.
     * Processa mensagens "upsert" recebidas do servidor.
     */
    void subscriberLoop();

    /**
     * @brief Processa uma mensagem "set" recebida do servidor.
     * @param payload JSON do payload recebido.
     */
    void processSetMessage(const std::string& payload);

    /**
     * @brief Aplica upsert em TireInfo: resolve Sensor → ID, INSERT ON DUPLICATE KEY UPDATE.
     * @param sensorId ID numérico do sensor.
     * @param manufacturer Fabricante (truncado em 50).
     * @param model Modelo (truncado em 50).
     * @param operatorName Operador (truncado em 50).
     * @param generalCondition Condição (truncado em 50).
     * @param mountDate Data de montagem (datetime).
     * @return true se aplicado com sucesso, false se sensor desconhecido.
     */
    bool applyUpsert(int sensorId, const std::string& manufacturer,
                     const std::string& model, const std::string& operatorName,
                     const std::string& generalCondition,
                     const std::string& mountDate);

    /**
     * @brief Publica resposta de confirmação/erro ao servidor.
     * @param sensorId ID do sensor.
     * @param ok true para sucesso, false para erro.
     * @param errorMsg Mensagem de erro (vazia se ok).
     */
    void publishResponse(int sensorId, bool ok, const std::string& errorMsg = "");

    /**
     * @brief Trunca string para no máximo maxLen caracteres.
     */
    [[nodiscard]] static std::string truncate(const std::string& str, size_t maxLen);

    /**
     * @brief Constrói o tópico MQTT para este dispositivo.
     * @param suffix Sufixo do tópico (ex: "tireinfo", "tireinfo/set", "tireinfo/response").
     */
    [[nodiscard]] std::string buildTopic(const std::string& suffix) const;

    // --- Dependências injetadas ---
    DBDataExanger& m_db;
    src::TelemetrySender* m_sender;
    std::string m_deviceId;
    int m_publishIntervalSec;

    // --- Estado de threads ---
    std::atomic<bool> m_running{false};
    std::thread m_publishThread;
    std::thread m_subscriberThread;

    // --- Constantes ---
    static constexpr int kMqttQosPeriodic = 0;   // QoS 0 para periódico
    static constexpr int kMqttQosSet = 1;        // QoS 1 para set e response
    static constexpr size_t kTireInfoFieldMaxLen = 50;  // CHAR(50) no CDI
    static constexpr int kSubscriberRestartDelaySec = 5;
};

#endif /* TIREINFOSYNC_H_ */