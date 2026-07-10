// TelemetrySender.h
#ifndef TELEMETRYSENDER_H
#define TELEMETRYSENDER_H

#include <string>
#include <functional>

namespace src {

class TelemetrySender {
public:
	using Callback = std::function<void(int, std::string)>;

	/**
	 * Envia mensagem via telemetry_send (injeta Device no payload).
	 * Usado para tópico "tel_data" — compatibilidade com mqtt_telemetry.py.
	 */
	void send(std::string topic, std::string message, Callback callback);

	/**
	 * Envia mensagem via telemetry_send_raw (NÃO injeta Device).
	 * Usado para tópicos CDI/{DeviceID}/... onde o device está no tópico.
	 */
	void sendRaw(std::string topic, std::string message, Callback callback);
};

}  // namespace src

#endif  // TELEMETRYSENDER_H
