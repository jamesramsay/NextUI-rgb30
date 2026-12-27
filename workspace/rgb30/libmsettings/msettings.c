// rgb30
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <errno.h>
#include <sys/stat.h>
#include <string.h>

#include "msettings.h"

///////////////////////////////////////

typedef struct SettingsV1 {
	int version; // future proofing
	int brightness;
	int colortemperature;
	int headphones;
	int speaker;
	int contrast;
	int saturation;
	int exposure;
	int unused[2]; // for future use
	// NOTE: doesn't really need to be persisted but still needs to be shared
	int jack;
	int audiosink; // AUDIO_SINK_*
} SettingsV1;

#define SETTINGS_VERSION 1
typedef SettingsV1 Settings;
static Settings DefaultSettings = {
	.version = SETTINGS_VERSION,
	.brightness = SETTINGS_DEFAULT_BRIGHTNESS,
	.colortemperature = SETTINGS_DEFAULT_COLORTEMP,
	.headphones = SETTINGS_DEFAULT_HEADPHONE_VOLUME,
	.speaker = SETTINGS_DEFAULT_VOLUME,
	.contrast = SETTINGS_DEFAULT_CONTRAST,
	.saturation = SETTINGS_DEFAULT_SATURATION,
	.exposure = SETTINGS_DEFAULT_EXPOSURE,
	.jack = 0,
	.audiosink = AUDIO_SINK_DEFAULT,
};
static Settings* settings;

#define SHM_KEY "/SharedSettings"
static char SettingsPath[256];
static int shm_fd = -1;
static int is_host = 0;
static int shm_size = sizeof(Settings);

#define BACKLIGHT_PATH "/sys/class/backlight/backlight"
// rk817 codec simple controls, as used by ArkOS and MyMinUI on RK3566
#define VOLUME_CONTROL "Master"
// dArkOS's own speaker/headphone switch
#define HEADPHONE_SWITCH "/usr/local/bin/headphone-audio-switch.sh"

int scaleBrightness(int);
int scaleVolume(int);

int getInt(char* path) {
	int i = 0;
	FILE *file = fopen(path, "r");
	if (file!=NULL) {
		fscanf(file, "%i", &i);
		fclose(file);
	}
	return i;
}
void putFile(char* path, char* contents) {
	FILE* file = fopen(path, "w");
	if (file) {
		fputs(contents, file);
		fclose(file);
	}
}
void putInt(char* path, int value) {
	char buffer[8];
	sprintf(buffer, "%d", value);
	putFile(path, buffer);
}

void touch(char* path) {
	close(open(path, O_RDWR|O_CREAT, 0777));
}
int exactMatch(char* str1, char* str2) {
	if (!str1 || !str2) return 0; // NULL isn't safe here
	int len1 = strlen(str1);
	if (len1!=strlen(str2)) return 0;
	return (strncmp(str1,str2,len1)==0);
}

// Accept only a complete V1 record; damaged files use defaults.
static void loadSettings(void) {
	FILE *file = fopen(SettingsPath, "rb");
	if (!file) return;

	Settings saved;
	if (fread(&saved, sizeof(saved), 1, file) == 1 &&
		saved.version == SETTINGS_VERSION && fgetc(file) == EOF && !ferror(file)) {
		memcpy(settings, &saved, sizeof(saved));
	}
	fclose(file);
}

void InitSettings(void) {
	sprintf(SettingsPath, "%s/msettings.bin", getenv("USERDATA_PATH"));

	shm_fd = shm_open(SHM_KEY, O_RDWR | O_CREAT | O_EXCL, 0644); // see if it exists
	if (shm_fd==-1 && errno==EEXIST) { // already exists
		shm_fd = shm_open(SHM_KEY, O_RDWR, 0644);
		settings = mmap(NULL, shm_size, PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd, 0);
	}
	else { // host (keymon)
		is_host = 1;
		ftruncate(shm_fd, shm_size);
		settings = mmap(NULL, shm_size, PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd, 0);

		memcpy(settings, &DefaultSettings, shm_size);
		loadSettings();
	}

	// dArkOS switches the Playback Path between SPK and HP from a udev rule
	// on jack changes. Its script also picks the right path at startup, in
	// case the restored mixer state is stale.
	if (is_host && GetAudioSink() == AUDIO_SINK_DEFAULT && access(HEADPHONE_SWITCH, X_OK) == 0)
		system(HEADPHONE_SWITCH " >/dev/null 2>&1");

	SetVolume(GetVolume());
	SetBrightness(GetBrightness());
}
int InitializedSettings(void) {
	return (settings != NULL);
}
void QuitSettings(void) {
	munmap(settings, shm_size);
	if (is_host) shm_unlink(SHM_KEY);
}
static inline void SaveSettings(void) {
	int fd = open(SettingsPath, O_CREAT|O_WRONLY|O_TRUNC, 0644);
	if (fd>=0) {
		write(fd, settings, shm_size);
		close(fd);
		sync();
	}
}

///////// Getters exposed in public API

int GetBrightness(void) { // 0-10
	return settings->brightness;
}
int GetColortemp(void) {
	return settings->colortemperature;
}
int GetVolume(void) { // 0-20
	if(settings->jack || settings->audiosink != AUDIO_SINK_DEFAULT)
		return settings->headphones;

	return settings->speaker;
}
int GetContrast(void) {
	return settings->contrast;
}
int GetSaturation(void) {
	return settings->saturation;
}
int GetExposure(void) {
	return settings->exposure;
}
// The RGB30 has no display calibration hardware.
int GetDisplayCalEnabled(void) {
	return 0;
}
int GetDisplayCalRedGain(void) {
	return 100;
}
int GetDisplayCalGreenGain(void) {
	return 100;
}
int GetDisplayCalBlueGain(void) {
	return 100;
}
// monitored and set by keymon
int GetJack(void) {
	return settings->jack;
}
// monitored and set by thread in audiomon
int GetAudioSink(void) {
	return settings->audiosink;
}
// TODO: HDMI output. dArkOS forces HDMI-A-1 to 1280x720 on the kernel command line.
int GetHDMI(void) {
	return 0;
}

///////// Setters exposed in public API

void SetBrightness(int value) {
	SetRawBrightness(scaleBrightness(value));
	settings->brightness = value;
	SaveSettings();
}
// The RGB30 has no hardware for colour temperature, contrast, saturation or
// exposure. The settings app hides them; these setters only store the value
// for shared code that still calls them.
void SetColortemp(int value) {
	settings->colortemperature = value;
	SaveSettings();
}
void SetContrast(int value) {
	settings->contrast = value;
	SaveSettings();
}
void SetSaturation(int value) {
	settings->saturation = value;
	SaveSettings();
}
void SetExposure(int value){
	settings->exposure = value;
	SaveSettings();
}
void SetDisplayCalEnabled(int value) {
	(void)value;
}
void SetDisplayCalRedGain(int value) {
	(void)value;
}
void SetDisplayCalGreenGain(int value) {
	(void)value;
}
void SetDisplayCalBlueGain(int value) {
	(void)value;
}
void SetVolume(int value) // 0-20
{
	SetRawVolume(scaleVolume(value));
	if (settings->jack || settings->audiosink != AUDIO_SINK_DEFAULT)
		settings->headphones = value;
	else
		settings->speaker = value;
	SaveSettings();
}
void SetJack(int value) {
	settings->jack = value;
	SetVolume(GetVolume());
}
// monitored and set by thread in audiomon
void SetAudioSink(int value) {
	settings->audiosink = value;
	SetVolume(GetVolume());
}
void SetHDMI(int value) {
	(void)value;
}

///////// Platform specific scaling

int scaleVolume(int value) {
	return value * 5; // scale 0-20 to 0-100
}

// Percent of max_brightness. The low end stays visible.
int scaleBrightness(int value) {
	static const int percent[] = { 2, 4, 6, 10, 16, 24, 34, 46, 60, 78, 100 };
	if (value < 0 || value > 10)
		value = 4;
	return percent[value];
}

///////// Platform specific, unscaled accessors

// in: 0-100 percent of max_brightness
void SetRawBrightness(int val) {
	int max = getInt(BACKLIGHT_PATH "/max_brightness");
	if (max <= 0)
		max = 255;
	putInt(BACKLIGHT_PATH "/brightness", (val * max) / 100);
}
void SetRawColortemp(int val) {
	(void)val;
}
void SetRawVolume(int val) { // in: 0-100
	char cmd[128];
	snprintf(cmd, sizeof(cmd), "amixer -q -M sset '" VOLUME_CONTROL "' %d%% >/dev/null 2>&1", val);
	system(cmd);
}
void SetRawContrast(int val){
	(void)val;
}
void SetRawSaturation(int val){
	(void)val;
}
void SetRawExposure(int val){
	(void)val;
}
void SetRawDisplayCal(int enabled, int red_gain, int green_gain, int blue_gain) {
	(void)enabled; (void)red_gain; (void)green_gain; (void)blue_gain;
}
