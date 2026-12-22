/*
 * Copyright (C) 2023 Linaro Ltd.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
#define LOG_TAG "android.hardware.thermal-service.linaro-generic"

#include "Thermal.h"

#include <android-base/logging.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>

// libutils:
using ::android::Looper;

using aidl::android::hardware::thermal::impl::linaro_generic::Thermal;

/*
 * TODO : more accurate exit values
 */
typedef enum {
	THERMAL_HAL_OK,
	THERMAL_HAL_INTERNAL_ERROR,
} thermal_hal_error_t;

static int shutdown(thermal_hal_error_t exit_code)
{
	LOG(ERROR) << "Thermal Service is shutting down";
	exit(exit_code);
}

static int transportCallback(__attribute__((unused)) int fd, __attribute__((unused)) int event,
			     __attribute__((unused)) void *data)
{
	/* AIDL (NDK) binder commands, polled from the looper: single-threaded service */
	ABinderProcess_handlePolledCommands();
	return 1;
}

static bool setupTransportCallback(Looper *looper)
{
	int fd;

	if (ABinderProcess_setupPolling(&fd) != STATUS_OK || fd < 0)
		return false;

	if (!looper->addFd(fd, 0, Looper::EVENT_INPUT, transportCallback, NULL))
		return false;

	return true;
}

int main(int /* argc */, char** /* argv */)
{
	ABinderProcess_setThreadPoolMaxThreadCount(0);
	std::shared_ptr<Thermal> thermal;
	Looper *looper;

	LOG(DEBUG) << "Thermal HAL Service generic starting...";

	looper = new Looper(false);
	if (looper == nullptr) {
		LOG(ERROR) << "Failed to create looper object";
		return shutdown(THERMAL_HAL_INTERNAL_ERROR);
	}

	try {
		thermal = ndk::SharedRefBase::make<Thermal>(looper);
		if (thermal == nullptr) {
			LOG(ERROR) << "Error creating an instance of ThermalHAL.  Exiting...";
			return shutdown(THERMAL_HAL_INTERNAL_ERROR);
		}
	}

	catch(std::string error) {
		LOG(ERROR) << "Exception when creating Thermal object error: " << error;
		return shutdown(THERMAL_HAL_INTERNAL_ERROR);
	}

	//
	// No threads for the transport layer. They are not needed for
	// our purpose.  Furthermore, adding threads will lead us to
	// the locking hell and an unexpected behavior with the
	// netlink thermal protocol.
	//
	if (!setupTransportCallback(looper)) {
		LOG(ERROR) << "Failed to setup transport callback";
		return shutdown(THERMAL_HAL_INTERNAL_ERROR);
	}

	const std::string instance = std::string() + Thermal::descriptor + "/default";
	binder_status_t status =
            AServiceManager_addService(thermal->asBinder().get(), instance.c_str());
	CHECK(status == STATUS_OK);

	/*
	 * Binder is served from the looper (setupTransportCallback, polled binder fd), together with
	 * the thermal netlink event fd. ABinderProcess_joinThreadPool() would block this thread in
	 * binder forever and the looper (thermal trip events -> framework callbacks) would never run.
	 */
	for (;;)
		looper->pollAll(-1);

	return EXIT_FAILURE;  // should not reach
}
