// rgb30
#include <stdio.h>
#include <stdlib.h>
#include <linux/fb.h>
#include <sys/ioctl.h>
#include <sys/mman.h>

#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <errno.h>
#include <assert.h>

#include <msettings.h>

#include "defines.h"
#include "platform.h"
#include "api.h"
#include "utils.h"

#include "scaler.h"
#include <time.h>
#include <sys/time.h>
#include <pthread.h>

#include <dirent.h>
#include <stdint.h>

#define RGB30_INPUT_COUNT 8
#define EV_KEY 0x01
#define EV_ABS 0x03

// rk817 battery and charger
#define BATTERY_PATH "/sys/class/power_supply/battery"
#define BACKLIGHT_PATH "/sys/class/backlight/backlight"
// rk805 pwrkey: event0 on dArkOS, but find it by name in case the order moves
#define POWER_KEY_NAME "rk805 pwrkey"
#define BUILTIN_PAD_NAME "retrogame_joypad"
#define VOLUME_KEYS_NAME "gpio-keys"

struct input_event {
	struct timeval time;
	uint16_t type;
	uint16_t code;
	int32_t value;
};

static int input_fds[RGB30_INPUT_COUNT];
static uint32_t last_input_scan = 0;
static int wake_fd = -1;

// Select+Start stands in for Menu until a real Menu press (CODE_MENU) is seen.
static int has_menu_button = 0;
static int menu_chord_active = 0;

static void input_name(int i, char* name, size_t size) {
	char name_path[128];
	snprintf(name_path, sizeof(name_path), "/sys/class/input/event%i/device/name", i);
	name[0] = '\0';
	getFile(name_path, name, size);
	trimTrailingNewlines(name);
}

static void close_evdev_input(int i) {
	if (i < 0 || i >= RGB30_INPUT_COUNT || input_fds[i] < 0)
		return;
	close(input_fds[i]);
	input_fds[i] = -1;
}

static void open_evdev_input(int i) {
	char path[64];
	snprintf(path, sizeof(path), "/dev/input/event%i", i);

	input_fds[i] = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	if (input_fds[i] < 0)
		return;

	char name[256];
	input_name(i, name, sizeof(name));
	LOG_info("Opening input event%i: %s\n", i, name[0] ? name : "?");
}

// Only the built-in controls are read raw. External pads also get event
// nodes, but their codes mean something else (and they arrive via SDL).
static int is_builtin_input(int i) {
	char name[256];
	input_name(i, name, sizeof(name));
	return strcmp(name, BUILTIN_PAD_NAME) == 0
		|| strcmp(name, VOLUME_KEYS_NAME) == 0
		|| strcmp(name, POWER_KEY_NAME) == 0;
}

static void scan_evdev_inputs(void) {
	uint32_t now = SDL_GetTicks();
	if (last_input_scan && now - last_input_scan < 2000)
		return;
	last_input_scan = now;

	for (int i = 0; i < RGB30_INPUT_COUNT; i++) {
		char path[64];
		snprintf(path, sizeof(path), "/dev/input/event%i", i);
		int connected = exists(path);
		if (input_fds[i] < 0 && connected && is_builtin_input(i))
			open_evdev_input(i);
		else if (input_fds[i] >= 0 && !connected)
			close_evdev_input(i);
	}
}

static int power_key_event(void) {
	for (int i = 0; i < RGB30_INPUT_COUNT; i++) {
		char name[256];
		input_name(i, name, sizeof(name));
		if (strcmp(name, POWER_KEY_NAME) == 0)
			return i;
	}
	return -1;
}

static void open_wake_fd(void) {
	int event = power_key_event();
	if (event < 0)
		return;
	char path[64];
	snprintf(path, sizeof(path), "/dev/input/event%i", event);
	wake_fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
}

static void apply_button_state(int btn, int id, int pressed, uint32_t tick) {
	if (btn == BTN_NONE || id < 0)
		return;

	if (!pressed) {
		if (pad.is_pressed & btn) {
			pad.is_pressed &= ~btn;
			pad.just_repeated &= ~btn;
			pad.just_released |= btn;
		}
	}
	else if ((pad.is_pressed & btn) == BTN_NONE) {
		pad.just_pressed |= btn;
		pad.just_repeated |= btn;
		pad.is_pressed |= btn;
		pad.repeat_at[id] = tick + PAD_REPEAT_DELAY;
	}
}

static int button_from_code(int code, int *id) {
	     if (code == CODE_UP)       { *id = BTN_ID_DPAD_UP;    return BTN_DPAD_UP; }
	else if (code == CODE_DOWN)     { *id = BTN_ID_DPAD_DOWN;  return BTN_DPAD_DOWN; }
	else if (code == CODE_LEFT)     { *id = BTN_ID_DPAD_LEFT;  return BTN_DPAD_LEFT; }
	else if (code == CODE_RIGHT)    { *id = BTN_ID_DPAD_RIGHT; return BTN_DPAD_RIGHT; }
	else if (code == CODE_A)        { *id = BTN_ID_A;          return BTN_A; }
	else if (code == CODE_B)        { *id = BTN_ID_B;          return BTN_B; }
	else if (code == CODE_X)        { *id = BTN_ID_X;          return BTN_X; }
	else if (code == CODE_Y)        { *id = BTN_ID_Y;          return BTN_Y; }
	else if (code == CODE_START)    { *id = BTN_ID_START;      return BTN_START; }
	else if (code == CODE_SELECT)   { *id = BTN_ID_SELECT;     return BTN_SELECT; }
	else if (code == CODE_MENU)     { *id = BTN_ID_MENU;       return BTN_MENU; }
	else if (code == CODE_L1)       { *id = BTN_ID_L1;         return BTN_L1; }
	else if (code == CODE_L2)       { *id = BTN_ID_L2;         return BTN_L2; }
	else if (code == CODE_L3)       { *id = BTN_ID_L3;         return BTN_L3; }
	else if (code == CODE_R1)       { *id = BTN_ID_R1;         return BTN_R1; }
	else if (code == CODE_R2)       { *id = BTN_ID_R2;         return BTN_R2; }
	else if (code == CODE_R3)       { *id = BTN_ID_R3;         return BTN_R3; }
	else if (code == CODE_PLUS)     { *id = BTN_ID_PLUS;       return BTN_PLUS; }
	else if (code == CODE_MINUS)    { *id = BTN_ID_MINUS;      return BTN_MINUS; }
	else if (code == CODE_POWER)    { *id = BTN_ID_POWER;      return BTN_POWER; }
	return BTN_NONE;
}

static int button_from_joy(int joy, int *id) {
	     if (joy == JOY_A)        { *id = BTN_ID_A;          return BTN_A; }
	else if (joy == JOY_B)        { *id = BTN_ID_B;          return BTN_B; }
	else if (joy == JOY_X)        { *id = BTN_ID_X;          return BTN_X; }
	else if (joy == JOY_Y)        { *id = BTN_ID_Y;          return BTN_Y; }
	else if (joy == JOY_START)    { *id = BTN_ID_START;      return BTN_START; }
	else if (joy == JOY_SELECT)   { *id = BTN_ID_SELECT;     return BTN_SELECT; }
	else if (joy == JOY_MENU)     { *id = BTN_ID_MENU;       return BTN_MENU; }
	else if (joy == JOY_L1)       { *id = BTN_ID_L1;         return BTN_L1; }
	else if (joy == JOY_L2)       { *id = BTN_ID_L2;         return BTN_L2; }
	else if (joy == JOY_L3)       { *id = BTN_ID_L3;         return BTN_L3; }
	else if (joy == JOY_R1)       { *id = BTN_ID_R1;         return BTN_R1; }
	else if (joy == JOY_R2)       { *id = BTN_ID_R2;         return BTN_R2; }
	else if (joy == JOY_R3)       { *id = BTN_ID_R3;         return BTN_R3; }
	return BTN_NONE;
}

// While Select+Start are held together they report as Menu alone, so a game
// never sees the chord. Releasing either button ends it.
static void update_menu_chord(uint32_t tick) {
	if (has_menu_button)
		return;

	int chord = (pad.is_pressed & BTN_SELECT) && (pad.is_pressed & BTN_START);
	if (chord && !menu_chord_active) {
		menu_chord_active = 1;
		apply_button_state(BTN_SELECT, BTN_ID_SELECT, 0, tick);
		apply_button_state(BTN_START, BTN_ID_START, 0, tick);
		pad.just_pressed &= ~(BTN_SELECT | BTN_START);
		pad.just_released &= ~(BTN_SELECT | BTN_START);
		apply_button_state(BTN_MENU, BTN_ID_MENU, 1, tick);
	}
}

static void end_menu_chord(int btn, uint32_t tick) {
	if (!menu_chord_active || !(btn & (BTN_SELECT | BTN_START)))
		return;
	menu_chord_active = 0;
	apply_button_state(BTN_MENU, BTN_ID_MENU, 0, tick);
}

static SDL_Joystick **joysticks = NULL;
static int num_joysticks = 0;

// The built-in pad is read via evdev; SDL joysticks are for external pads only.
static int is_builtin_pad(const char *name) {
	return name && strcmp(name, BUILTIN_PAD_NAME) == 0;
}

void PLAT_initInput(void) {
	for (int i = 0; i < RGB30_INPUT_COUNT; i++)
		input_fds[i] = -1;
	last_input_scan = 0;

	if(SDL_InitSubSystem(SDL_INIT_JOYSTICK) < 0)
		LOG_error("Failed initializing joysticks: %s\n", SDL_GetError());
	SDL_JoystickEventState(SDL_ENABLE);
	int total = SDL_NumJoysticks();
	if (total > 0) {
		joysticks = (SDL_Joystick **)malloc(sizeof(SDL_Joystick *) * total);
		for (int i = 0; i < total; i++) {
			const char *name = SDL_JoystickNameForIndex(i);
			if (is_builtin_pad(name)) {
				LOG_info("Skipping built-in joystick %d: %s (handled via evdev)\n", i, name);
				continue;
			}
			SDL_Joystick *joy = SDL_JoystickOpen(i);
			if (!joy) {
				LOG_error("Failed to open joystick %d: %s\n", i, SDL_GetError());
				continue;
			}
			joysticks[num_joysticks++] = joy;
			LOG_info("Opening joystick %d: %s\n", i, SDL_JoystickName(joy));
		}
	}
	scan_evdev_inputs();
}

void PLAT_quitInput(void) {
	for (int i = 0; i < RGB30_INPUT_COUNT; i++)
		close_evdev_input(i);

	if (joysticks) {
		for (int i = 0; i < num_joysticks; i++) {
			if (SDL_JoystickGetAttached(joysticks[i])) {
				LOG_info("Closing joystick %d: %s\n", i, SDL_JoystickName(joysticks[i]));
				SDL_JoystickClose(joysticks[i]);
			}
		}
		free(joysticks);
		joysticks = NULL;
		num_joysticks = 0;
	}
	if (wake_fd >= 0) {
		close(wake_fd);
		wake_fd = -1;
	}
	SDL_QuitSubSystem(SDL_INIT_JOYSTICK);
}

static void poll_sdl_input(uint32_t tick) {
	SDL_Event event;
	while (SDL_PollEvent(&event)) {
		int btn = BTN_NONE;
		int pressed = 0;
		int id = -1;

		if (event.type == SDL_JOYBUTTONDOWN || event.type == SDL_JOYBUTTONUP) {
			pressed = event.type == SDL_JOYBUTTONDOWN;
			btn = button_from_joy(event.jbutton.button, &id);
		}
		else if (event.type == SDL_JOYHATMOTION) {
			int hat = event.jhat.value;
			apply_button_state(BTN_DPAD_UP, BTN_ID_DPAD_UP, hat & SDL_HAT_UP, tick);
			apply_button_state(BTN_DPAD_DOWN, BTN_ID_DPAD_DOWN, hat & SDL_HAT_DOWN, tick);
			apply_button_state(BTN_DPAD_LEFT, BTN_ID_DPAD_LEFT, hat & SDL_HAT_LEFT, tick);
			apply_button_state(BTN_DPAD_RIGHT, BTN_ID_DPAD_RIGHT, hat & SDL_HAT_RIGHT, tick);
			continue;
		}
		else if (event.type == SDL_JOYAXISMOTION) {
			int axis = event.jaxis.axis;
			int val = event.jaxis.value;
			if (axis == 0) {
				pad.laxis.x = val;
				PAD_setAnalog(BTN_ID_ANALOG_LEFT, BTN_ID_ANALOG_RIGHT, val, tick + PAD_REPEAT_DELAY);
			}
			else if (axis == 1) {
				pad.laxis.y = val;
				PAD_setAnalog(BTN_ID_ANALOG_UP, BTN_ID_ANALOG_DOWN, val, tick + PAD_REPEAT_DELAY);
			}
			continue;
		}
		else if (event.type == SDL_QUIT) {
			PWR_powerOff(0);
			continue;
		}
		else if (event.type == SDL_JOYDEVICEADDED || event.type == SDL_JOYDEVICEREMOVED) {
			PAD_update(&event);
			continue;
		}

		apply_button_state(btn, id, pressed, tick);
	}
}

// singleadc-joypad reports sticks as signed values; scale them to SDL's range.
// Measured full deflection on hardware is about +/-1500 to 1700.
#define RAW_AXIS_MAX 1600
static int scale_axis(int value) {
	int scaled = (value * 32767) / RAW_AXIS_MAX;
	if (scaled > 32767) return 32767;
	if (scaled < -32768) return -32768;
	return scaled;
}

static void poll_evdev_input(uint32_t tick) {
	struct input_event event;

	for (int i = 0; i < RGB30_INPUT_COUNT; i++) {
		int input = input_fds[i];
		if (input < 0)
			continue;

		errno = 0;
		while (read(input, &event, sizeof(event)) == sizeof(event)) {
			if (event.type == EV_KEY) {
				if (event.value > 1)
					continue;
				int id = -1;
				int btn = button_from_code(event.code, &id);
				if (btn == BTN_MENU && !has_menu_button) {
					LOG_info("Menu button found, disabling Select+Start chord\n");
					has_menu_button = 1;
				}
				if (!event.value)
					end_menu_chord(btn, tick);
				if (menu_chord_active && (btn & (BTN_SELECT | BTN_START)))
					continue;
				apply_button_state(btn, id, event.value, tick);
				update_menu_chord(tick);
			}
			else if (event.type == EV_ABS) {
				if (event.code == AXIS_LX) {
					pad.laxis.x = scale_axis(event.value);
					PAD_setAnalog(BTN_ID_ANALOG_LEFT, BTN_ID_ANALOG_RIGHT, pad.laxis.x, tick + PAD_REPEAT_DELAY);
				}
				else if (event.code == AXIS_LY) {
					pad.laxis.y = scale_axis(event.value);
					PAD_setAnalog(BTN_ID_ANALOG_UP, BTN_ID_ANALOG_DOWN, pad.laxis.y, tick + PAD_REPEAT_DELAY);
				}
				else if (event.code == AXIS_RX) {
					pad.raxis.x = scale_axis(event.value);
				}
				else if (event.code == AXIS_RY) {
					pad.raxis.y = scale_axis(event.value);
				}
			}
		}

		if (errno && errno != EAGAIN && errno != EWOULDBLOCK)
			close_evdev_input(i);
	}
}

// wake_fd is a second, independent open of the power key used by
// PLAT_shouldWake. It must be kept drained while awake, otherwise the release
// that triggered sleep is still buffered and the device wakes instantly.
static void drain_wake_fd(void) {
	if (wake_fd < 0)
		open_wake_fd();
	if (wake_fd < 0) return;

	struct input_event event;
	errno = 0;
	while (read(wake_fd, &event, sizeof(event)) == sizeof(event));
	if (errno && errno != EAGAIN && errno != EWOULDBLOCK) {
		close(wake_fd);
		wake_fd = -1;
	}
}

void PLAT_pollInput(void) {
	pad.just_pressed = BTN_NONE;
	pad.just_released = BTN_NONE;
	pad.just_repeated = BTN_NONE;

	uint32_t tick = SDL_GetTicks();
	for (int i = 0; i < BTN_ID_COUNT; i++) {
		int btn = 1 << i;
		if ((pad.is_pressed & btn) && (tick >= pad.repeat_at[i])) {
			pad.just_repeated |= btn;
			pad.repeat_at[i] += PAD_REPEAT_INTERVAL;
		}
	}

	scan_evdev_inputs();
	poll_sdl_input(tick);
	poll_evdev_input(tick);

	drain_wake_fd();
}

void PLAT_updateInput(const SDL_Event *event) {
	switch (event->type) {
	case SDL_JOYDEVICEADDED: {
		int device_index = event->jdevice.which;
		const char *name = SDL_JoystickNameForIndex(device_index);
		if (is_builtin_pad(name)) {
			LOG_info("Skipping built-in joystick %d: %s (handled via evdev)\n", device_index, name);
			break;
		}
		SDL_Joystick *new_joy = SDL_JoystickOpen(device_index);
		if (new_joy) {
			joysticks = realloc(joysticks, sizeof(SDL_Joystick *) * (num_joysticks + 1));
			joysticks[num_joysticks++] = new_joy;
			LOG_info("Joystick added at index %d: %s\n", device_index, SDL_JoystickName(new_joy));
		} else {
			LOG_error("Failed to open added joystick at index %d: %s\n", device_index, SDL_GetError());
		}
		break;
	}

	case SDL_JOYDEVICEREMOVED: {
		SDL_JoystickID removed_id = event->jdevice.which;
		for (int i = 0; i < num_joysticks; ++i) {
			if (SDL_JoystickInstanceID(joysticks[i]) == removed_id) {
				LOG_info("Joystick removed: %s\n", SDL_JoystickName(joysticks[i]));
				SDL_JoystickClose(joysticks[i]);

				for (int j = i; j < num_joysticks - 1; ++j)
					joysticks[j] = joysticks[j + 1];
				num_joysticks--;

				if (num_joysticks == 0) {
					free(joysticks);
					joysticks = NULL;
				} else {
					joysticks = realloc(joysticks, sizeof(SDL_Joystick *) * num_joysticks);
				}
				break;
			}
		}
		break;
	}

	default:
		break;
	}
}

// Square panel: same cropped integer scaling as the RG CubeXX.
int PLAT_supportsOverscan(void) { return 1; }

void PLAT_getBatteryStatus(int* is_charging, int* charge) {
	PLAT_getBatteryStatusFine(is_charging, charge);

	// worry less about battery and more about the game you're playing
	     if (*charge>80) *charge = 100;
	else if (*charge>60) *charge =  80;
	else if (*charge>40) *charge =  60;
	else if (*charge>20) *charge =  40;
	else if (*charge>10) *charge =  20;
	else           		 *charge =  10;
}

void PLAT_getCPUTemp() {
	perf.cpu_temp = getInt("/sys/class/thermal/thermal_zone0/temp")/1000;
}

void PLAT_getCPUSpeed()
{
	perf.cpu_speed = getInt("/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq")/1000;
}

void PLAT_getGPUTemp() {
	perf.gpu_temp = getInt("/sys/class/thermal/thermal_zone1/temp")/1000;
}

static struct WIFI_connection connection = {
	.valid = false,
	.freq = -1,
	.link_speed = -1,
	.noise = -1,
	.rssi = -1,
	.ip = {0},
	.ssid = {0},
};

static inline void connection_reset(struct WIFI_connection *connection_info)
{
	connection_info->valid = false;
	connection_info->freq = -1;
	connection_info->link_speed = -1;
	connection_info->noise = -1;
	connection_info->rssi = -1;
	*connection_info->ip = '\0';
	*connection_info->ssid = '\0';
}

static bool bluetoothConnected = false;

void PLAT_getNetworkStatus(int* is_online)
{
	if (WIFI_enabled())
		WIFI_connectionInfo(&connection);
	else
		connection_reset(&connection);

	if (is_online)
		*is_online = (connection.valid && connection.ssid[0] != '\0');

	if (BT_enabled())
		bluetoothConnected = PLAT_bluetoothConnected();
	else
		bluetoothConnected = false;
}

bool PLAT_btIsConnected(void)
{
	return bluetoothConnected;
}

ConnectionStrength PLAT_connectionStrength(void) {
	if (!WIFI_enabled() || !connection.valid || connection.rssi == -1)
		return SIGNAL_STRENGTH_OFF;
	else if (connection.rssi == 0)
		return SIGNAL_STRENGTH_DISCONNECTED;
	else if (connection.rssi >= -60)
		return SIGNAL_STRENGTH_HIGH;
	else if (connection.rssi >= -70)
		return SIGNAL_STRENGTH_MED;
	else
		return SIGNAL_STRENGTH_LOW;
}

void PLAT_getBatteryStatusFine(int *is_charging, int *charge)
{
	if (is_charging) {
		// plugged in, like tg5040's usb/online: battery/status reads "Full",
		// not "Charging", once a charged battery is on the charger
		*is_charging = getInt("/sys/class/power_supply/ac/online") ||
		               getInt("/sys/class/power_supply/usb/online");
	}
	if (charge) {
		*charge = getInt(BATTERY_PATH "/capacity");
	}
}

int PLAT_isUSBConnected(void)
{
	// The UDC reports "configured" once a host has enumerated us as a USB
	// gadget, which tells "connected to a computer" apart from a charger.
	DIR *dir = opendir("/sys/class/udc");
	if (!dir)
		return 0;

	int connected = 0;
	struct dirent *entry;
	while ((entry = readdir(dir)) != NULL)
	{
		if (entry->d_name[0] == '.')
			continue;

		char path[512];
		snprintf(path, sizeof(path), "/sys/class/udc/%s/state", entry->d_name);

		char state[32] = {0};
		getFile(path, state, sizeof(state));
		if (strncmp(state, "configured", 10) == 0)
		{
			connected = 1;
			break;
		}
	}

	closedir(dir);
	return connected;
}

void PLAT_enableBacklight(int enable) {
	if (enable) {
		putInt(BACKLIGHT_PATH "/bl_power", 0);
		SetBrightness(GetBrightness());
	}
	else {
		SetRawBrightness(0);
		putInt(BACKLIGHT_PATH "/bl_power", 4); // FB_BLANK_POWERDOWN
	}
}

void PLAT_powerOff(int reboot) {
	system("rm -f /tmp/nextui_exec && sync");
	sleep(2);

	SetRawVolume(MUTE_VOLUME_RAW);
	PLAT_enableBacklight(0);
	SND_quit();
	VIB_quit();
	PWR_quit();
	GFX_quit();

	if(reboot > 0)
		touch("/tmp/reboot");
	else
		touch("/tmp/poweroff");
	sync();
	exit(0);
}

// Suspend-to-RAM via skeleton/SYSTEM/rgb30/bin/suspend.
int PLAT_supportsDeepSleep(void) { return 1; }

int PLAT_shouldWake(void) {
	if (wake_fd < 0)
		open_wake_fd();
	if (wake_fd < 0) return 0;

	struct input_event event;
	int should_wake = 0;
	errno = 0;
	while (read(wake_fd, &event, sizeof(event)) == sizeof(event)) {
		if (event.type == EV_KEY && event.code == CODE_POWER && event.value == 0) {
			LOG_debug("PLAT_shouldWake: power key release, waking\n");
			should_wake = 1;
		}
	}
	if (errno && errno != EAGAIN && errno != EWOULDBLOCK) {
		close(wake_fd);
		wake_fd = -1;
	}
	return should_wake;
}

///////////////////////////////

void PLAT_setCPUSpeed(int speed) {
	const char* mode;
	switch (speed) {
		case CPU_SPEED_AUTO: mode = "auto"; break;
		case CPU_SPEED_PERFORMANCE: mode = "performance"; break;
		case CPU_SPEED_POWERSAVE: mode = "powersave"; break;
		default: return;
	}

	const char* system_path = getenv("SYSTEM_PATH");
	if (!system_path) {
		LOG_info("WARNING: SYSTEM_PATH not set, cannot run governor script\n");
		return;
	}
	char cmd[512];
	int n = snprintf(cmd, sizeof(cmd), "sh \"%s/bin/governor.sh\" \"%s\"", system_path, mode);
	if (n < 0 || n >= (int)sizeof(cmd)) {
		LOG_info("WARNING: SYSTEM_PATH too long for governor script path\n");
		return;
	}
	int ret = system(cmd);
	if (ret != 0) LOG_info("WARNING: governor script exited with status %d for mode '%s'\n", ret, mode);
}

// The RGB30 has no rumble motor.
void PLAT_setRumble(int strength) {
	(void)strength;
}

int PLAT_pickSampleRate(int requested, int max) {
	// bluetooth: allow limiting the maximum to improve compatibility
	// NOTE: called from SND_init before InitSettings, so msettings shared
	// memory (GetAudioSink) must not be touched here
	if(PLAT_bluetoothConnected())
		return MIN(requested, CFG_getBluetoothSamplingrateLimit());

	return MIN(requested, max);
}

char* PLAT_getModel(void) {
	return "Powkiddy RGB30";
}

void PLAT_getOsVersionInfo(char* output_str, size_t max_len)
{
	char title[128] = {0};
	char kernel[128] = {0};
	FILE *fp = popen("sed -n 's/^title=//p' /usr/share/plymouth/themes/text.plymouth 2>/dev/null", "r");
	if (fp) {
		fgets(title, sizeof(title), fp);
		pclose(fp);
	}
	getFile("/proc/sys/kernel/osrelease", kernel, sizeof(kernel));
	trimTrailingNewlines(title);
	trimTrailingNewlines(kernel);
	snprintf(output_str, max_len, "%s%s%s", title[0] ? title : "dArkOS", kernel[0] ? " / Linux " : "", kernel);
}

//////////////////////////////////////////////

int PLAT_setDateTime(int y, int m, int d, int h, int i, int s) {
	char cmd[512];
	sprintf(cmd, "date -s '%d-%d-%d %d:%d:%d'; hwclock -u -w", y,m,d,h,i,s);
	system(cmd);
	return 0;
}

#define MAX_LINE_LENGTH 200
#define ZONE_PATH "/usr/share/zoneinfo"
#define ZONE_TAB_PATH ZONE_PATH "/zone.tab"

static char cached_timezones[MAX_TIMEZONES][MAX_TZ_LENGTH];
static int cached_tz_count = -1;

int compare_timezones(const void *a, const void *b) {
	return strcmp((const char *)a, (const char *)b);
}

void PLAT_initTimezones() {
	if (cached_tz_count != -1) { // Already initialized
		return;
	}

	FILE *file = fopen(ZONE_TAB_PATH, "r");
	if (!file) {
		LOG_info("Error opening file %s\n", ZONE_TAB_PATH);
		return;
	}

	char line[MAX_LINE_LENGTH];
	cached_tz_count = 0;

	while (fgets(line, sizeof(line), file)) {
		// Skip comment lines
		if (line[0] == '#' || strlen(line) < 3) {
			continue;
		}

		char *token = strtok(line, "\t"); // Skip country code
		if (!token) continue;

		token = strtok(NULL, "\t"); // Skip latitude/longitude
		if (!token) continue;

		token = strtok(NULL, "\t\n"); // Extract timezone
		if (!token) continue;

		// Check for duplicates before adding
		int duplicate = 0;
		for (int i = 0; i < cached_tz_count; i++) {
			if (strcmp(cached_timezones[i], token) == 0) {
				duplicate = 1;
				break;
			}
		}

		if (!duplicate && cached_tz_count < MAX_TIMEZONES) {
			strncpy(cached_timezones[cached_tz_count], token, MAX_TZ_LENGTH - 1);
			cached_timezones[cached_tz_count][MAX_TZ_LENGTH - 1] = '\0'; // Ensure null-termination
			cached_tz_count++;
		}
	}

	fclose(file);

	// Sort the list alphabetically
	qsort(cached_timezones, cached_tz_count, MAX_TZ_LENGTH, compare_timezones);
}

void PLAT_getTimezones(char timezones[MAX_TIMEZONES][MAX_TZ_LENGTH], int *tz_count) {
	if (cached_tz_count == -1) {
		LOG_warn("Error: Timezones not initialized. Call PLAT_initTimezones first.\n");
		*tz_count = 0;
		return;
	}

	memcpy(timezones, cached_timezones, sizeof(cached_timezones));
	*tz_count = cached_tz_count;
}

char *PLAT_getCurrentTimezone() {
	char *output = (char *)malloc(256);
	if (!output) {
		return NULL;
	}
	FILE *fp = popen("timedatectl show -p Timezone --value 2>/dev/null", "r");
	if (!fp) {
		free(output);
		return NULL;
	}
	fgets(output, 256, fp);
	pclose(fp);
	trimTrailingNewlines(output);

	return output;
}

void PLAT_setCurrentTimezone(const char* tz) {
	if (cached_tz_count == -1) {
		LOG_warn("Error: Timezones not initialized. Call PLAT_initTimezones first.\n");
		return;
	}

	char cmd[512];
	snprintf(cmd, sizeof(cmd), "timedatectl set-timezone '%s'", tz);
	system(cmd);
}

bool PLAT_getNetworkTimeSync(void) {
	char output[16] = {0};
	FILE *fp = popen("timedatectl show -p NTP --value 2>/dev/null", "r");
	if (!fp) {
		return false;
	}
	fgets(output, sizeof(output), fp);
	pclose(fp);
	return output[0] == 'y' || output[0] == 'Y';
}

void PLAT_setNetworkTimeSync(bool on) {
	system(on ? "timedatectl set-ntp true" : "timedatectl set-ntp false");
}

/////////////////////////

// We use the generic video implementation here
#include "generic_video.c"

/////////////////////////

// WiFi via NetworkManager (dArkOS)
#include "wifi_nm.c"

/////////////////////////

// We use the generic bluetooth implementation here, on top of dArkOS's
// bluez and BlueALSA services (etc/bluetooth/bt_init.sh)
#include "generic_bt.c"
