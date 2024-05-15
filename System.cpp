//============================================================================
// Name        : tpms.cpp
// Author      : Cesar Daltoe Berci
// Version     :
// Copyright   : Your copyright notice
// Description : Hello World in C++, Ansi-style
//============================================================================

#include "System.h"

#include <iostream>

#include <iostream>
#include <unistd.h>
#include <iostream>
#include <sstream>
#include <map>
#include <thread>
#include <queue>
#include <mutex>

#include "src/DBDataExanger.h"
#include "src/TelemetrySender.h"

using namespace std;
using namespace src;

std::queue<std::string> messageStack;
mutex mtx;

void showContent(void)
{
	cout << "****   TPMS TELEMETRY  ****" << endl;
	cout << "Copyright: K2On" << endl;
	cout << "Author: Cesar Daltoe Berci" << endl;
	cout << "Version: ";
	cout << completeVersion << endl
		 << endl
		 << endl;
	exit(0);
}

void tpms_callback(int result, std::string message)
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

	DBDataExanger *db_tpms = new DBDataExanger("TPMS");
	DBDataExanger *db_localtag = new DBDataExanger("LOCALTAG");

	TelemetrySender sender;

	int sync_time = db_tpms->getSyncTime();
	printf("Synchronization period defined for: %d seconds\n", sync_time);

	int n_tires = db_tpms->getTireCount();
	int last_log_id = db_tpms->getMaxId();
	uint8_t tpms_online = 1;

	int last_alarm_id = db_localtag->getQueryResultInt("SELECT MAX(alarm_id) FROM Alarms");

	while (true)
	{
		// TPMS

		nlohmann::json data;
		if (db_tpms->getMaxId() - last_log_id >= n_tires)
		{
			data = db_tpms->getQueryResultJson("SELECT TireID,TrailerPosition,TimeStamp,SensorID,Temperature,Pressure,StatusByte FROM Log WHERE ID > " + to_string(last_log_id));
			last_log_id = db_tpms->getMaxId();
			tpms_online = 1;
		}
		else
		{
			data = nlohmann::json::array();
			tpms_online = 0;
		}

		// LocalTag
		nlohmann::json alarm_data;
		if (db_localtag->getQueryResultInt("SELECT MAX(alarm_id) FROM Alarms") - last_alarm_id > 0)
		{
			alarm_data = db_localtag->getQueryResultJson("SELECT tag_id,distance,`timestamp`,tag_type FROM Alarms WHERE alarm_id > " + to_string(last_alarm_id));
			last_alarm_id = db_localtag->getQueryResultInt("SELECT MAX(alarm_id) FROM Alarms");
		}
		else		
			alarm_data = nlohmann::json::array();	

		int localtag_online =
		db_localtag->getQueryResultInt("SELECT int_value FROM Config WHERE key_name = 'online'");			

		nlohmann::json message;
		message["tdt"] = data; // tpms data
		message["adt"] = alarm_data; // alarm data
		message["sct"] = sync_time; // sync time
		message["tst"] = tpms_online; // tpms state
		message["lst"] = localtag_online; // localtag state

		std::cout << "larms_id: " << last_alarm_id << " tpms id: " << last_log_id << std::endl;
		std::cout << message.dump() << std::endl;

		sender.send("tel_data", message.dump(), tpms_callback);

		n_tires = db_tpms->getTireCount();		
		int new_sync_time = db_tpms->getSyncTime();
		if (new_sync_time != sync_time)
		{
			sync_time = new_sync_time;
			printf("Synchronization period re-defined for: %d seconds\n", sync_time);
		}

		sleep(sync_time); // Wait for sync_time seconds
	}
	return 0;
}
