/////////////////////////////////////////////////////////////////////////////////////////

// File: rgb30/platform/wifi_nm.c
// WiFi through NetworkManager, which owns wlan0 on dArkOS. Implements the same
// PLAT_wifi* hooks as common/generic_wifi.c (wpa_cli), which can't be used here:
// dArkOS's wpa_supplicant runs as NetworkManager's D-Bus backend with no
// control sockets.
// Tool dependencies: nmcli, iproute2 (ip command)
// Included from platform.c.

/////////////////////////////////////////////////////////////////////////////////////////

bool PLAT_hasWifi() { return true; }

#define WIFI_INTERFACE "wlan0"
#define NMCLI "nmcli"

#define wifilog(fmt, ...) \
	LOG_note(PLAT_wifiDiagnosticsEnabled() ? LOG_INFO : LOG_DEBUG, fmt, ##__VA_ARGS__)

static int wifi_run_cmd(const char *cmd, char *output, size_t output_len) {
	wifilog("Running command: %s\n", cmd);
	FILE *fp = popen(cmd, "r");
	if (!fp) {
		LOG_error("wifi_run_cmd: failed to run command: %s\n", cmd);
		return -1;
	}

	if (output && output_len > 0) {
		output[0] = '\0';
		size_t total = 0;
		char buf[256];
		while (fgets(buf, sizeof(buf), fp) && total < output_len - 1) {
			size_t len = strlen(buf);
			if (total + len >= output_len)
				len = output_len - total - 1;
			memcpy(output + total, buf, len);
			total += len;
		}
		output[total] = '\0';
	}

	int status = pclose(fp);
	int exit_code = WEXITSTATUS(status);
	wifilog("Command exit code: %d\n", exit_code);
	return exit_code;
}

// Single-quote a value for the shell.
static void wifi_shell_quote(char *dest, const char *src, size_t dest_len) {
	size_t j = 0;
	if (j < dest_len - 1) dest[j++] = '\'';
	for (size_t i = 0; src[i] && j < dest_len - 5; i++) {
		if (src[i] == '\'') {
			dest[j++] = '\'';
			dest[j++] = '\\';
			dest[j++] = '\'';
			dest[j++] = '\'';
		}
		else {
			dest[j++] = src[i];
		}
	}
	if (j < dest_len - 1) dest[j++] = '\'';
	dest[j] = '\0';
}

// Split one line of `nmcli -t` output into fields. nmcli escapes ':' and
// '\' inside values with a backslash. Returns the number of fields.
static int nm_split(char *line, char **fields, int max) {
	int n = 0;
	char *out = line;
	fields[n++] = out;
	for (char *in = line; *in; in++) {
		if (*in == '\\' && in[1]) {
			*out++ = *++in;
		}
		else if (*in == ':' && n < max) {
			*out++ = '\0';
			fields[n++] = out;
		}
		else {
			*out++ = *in;
		}
	}
	*out = '\0';
	return n;
}

// nmcli reports signal as 0-100%; NextUI expects dBm.
static int nm_signal_to_rssi(int percent) {
	return percent / 2 - 100;
}

static bool wifi_get_ip(char *ip, size_t len) {
	char output[256];
	if (wifi_run_cmd("ip -4 addr show " WIFI_INTERFACE " 2>/dev/null | grep -o 'inet [0-9.]*' | cut -d' ' -f2", output, sizeof(output)) == 0 && output[0] != '\0') {
		trimTrailingNewlines(output);
		strncpy(ip, output, len - 1);
		ip[len - 1] = '\0';
		return true;
	}
	ip[0] = '\0';
	return false;
}

void PLAT_wifiInit() {
	PLAT_wifiDiagnosticsEnable(CFG_getWifiDiagnostics());
	wifilog("Wifi init\n");
}

bool PLAT_wifiEnabled() {
	return CFG_getWifi();
}

void PLAT_wifiEnable(bool on) {
	wifilog("turning wifi %s...\n", on ? "on" : "off");
	CFG_setWifi(on);
	system(on ? NMCLI " radio wifi on >/dev/null 2>&1" : NMCLI " radio wifi off >/dev/null 2>&1");
}

int PLAT_wifiScan(struct WIFI_network *networks, int max)
{
	if (!CFG_getWifi()) {
		LOG_error("PLAT_wifiScan: wifi is currently disabled.\n");
		return -1;
	}

	char results[16384];
	if (wifi_run_cmd(NMCLI " -t -f BSSID,FREQ,SIGNAL,SECURITY,SSID dev wifi list --rescan yes 2>/dev/null", results, sizeof(results)) != 0) {
		LOG_error("PLAT_wifiScan: failed to get scan results.\n");
		return -1;
	}
	wifilog("%s\n", results);

	// BSSID:FREQ:SIGNAL:SECURITY:SSID, e.g.
	// 04\:B4\:FE\:32\:F9\:73:2462 MHz:74:WPA2:frynet
	int count = 0;
	char *saveptr = NULL;
	for (char *line = strtok_r(results, "\n", &saveptr); line && count < max; line = strtok_r(NULL, "\n", &saveptr)) {
		char *f[5];
		if (nm_split(line, f, 5) < 5 || f[4][0] == '\0')
			continue;

		// The same SSID shows once per access point; keep the strongest.
		int rssi = nm_signal_to_rssi(atoi(f[2]));
		int dup = -1;
		for (int i = 0; i < count; i++) {
			if (strcmp(networks[i].ssid, f[4]) == 0) {
				dup = i;
				break;
			}
		}
		if (dup >= 0) {
			if (rssi > networks[dup].rssi)
				networks[dup].rssi = rssi;
			continue;
		}

		struct WIFI_network *network = &networks[count++];
		snprintf(network->bssid, sizeof(network->bssid), "%s", f[0]);
		snprintf(network->ssid, sizeof(network->ssid), "%s", f[4]);
		network->freq = atoi(f[1]);
		network->rssi = rssi;
		network->wps = false;
		if (containsString(f[3], "802.1X") || containsString(f[3], "EAP"))
			network->security = SECURITY_UNSUPPORTED;
		else if (containsString(f[3], "WPA2") || containsString(f[3], "WPA3"))
			network->security = SECURITY_WPA2_PSK;
		else if (containsString(f[3], "WPA"))
			network->security = SECURITY_WPA_PSK;
		else if (containsString(f[3], "WEP"))
			network->security = SECURITY_WEP;
		else
			network->security = SECURITY_NONE;
	}

	wifilog("PLAT_wifiScan: Found %d networks\n", count);
	return count;
}

bool PLAT_wifiConnected()
{
	if (!CFG_getWifi())
		return false;

	char output[64];
	if (wifi_run_cmd(NMCLI " -t -f GENERAL.STATE dev show " WIFI_INTERFACE " 2>/dev/null", output, sizeof(output)) != 0)
		return false;
	// GENERAL.STATE:100 (connected)
	return containsString(output, "(connected)");
}

int PLAT_wifiConnection(struct WIFI_connection *connection_info)
{
	if (!CFG_getWifi()) {
		connection_reset(connection_info);
		return -1;
	}

	char results[8192];
	if (wifi_run_cmd(NMCLI " -t -f ACTIVE,SSID,FREQ,SIGNAL,RATE dev wifi list --rescan no 2>/dev/null", results, sizeof(results)) != 0) {
		connection_reset(connection_info);
		return -1;
	}

	// ACTIVE:SSID:FREQ:SIGNAL:RATE, e.g. yes:frynet:2462 MHz:74:65 Mbit/s
	char *saveptr = NULL;
	for (char *line = strtok_r(results, "\n", &saveptr); line; line = strtok_r(NULL, "\n", &saveptr)) {
		char *f[5];
		if (nm_split(line, f, 5) < 5 || strcmp(f[0], "yes") != 0)
			continue;

		connection_info->valid = true;
		snprintf(connection_info->ssid, sizeof(connection_info->ssid), "%s", f[1]);
		connection_info->freq = atoi(f[2]);
		connection_info->rssi = nm_signal_to_rssi(atoi(f[3]));
		connection_info->link_speed = atoi(f[4]);
		connection_info->noise = -1;
		wifi_get_ip(connection_info->ip, sizeof(connection_info->ip));
		wifilog("Connected AP: %s, IP %s, %d dBm\n", connection_info->ssid, connection_info->ip, connection_info->rssi);
		return 0;
	}

	connection_reset(connection_info);
	return 0;
}

// NetworkManager names a WiFi profile after its SSID when nmcli creates it.
bool PLAT_wifiHasCredentials(char *ssid, WifiSecurityType sec)
{
	(void)sec;
	if (!CFG_getWifi())
		return false;

	char results[4096];
	if (wifi_run_cmd(NMCLI " -t -f NAME,TYPE con show 2>/dev/null", results, sizeof(results)) != 0)
		return false;

	char *saveptr = NULL;
	for (char *line = strtok_r(results, "\n", &saveptr); line; line = strtok_r(NULL, "\n", &saveptr)) {
		char *f[2];
		if (nm_split(line, f, 2) == 2 && strcmp(f[1], "802-11-wireless") == 0 && strcmp(f[0], ssid) == 0)
			return true;
	}
	return false;
}

void PLAT_wifiForget(char *ssid, WifiSecurityType sec)
{
	(void)sec;
	char quoted[SSID_MAX * 5];
	char cmd[512];
	wifi_shell_quote(quoted, ssid, sizeof(quoted));
	snprintf(cmd, sizeof(cmd), NMCLI " con delete id %s >/dev/null 2>&1", quoted);
	system(cmd);
	wifilog("PLAT_wifiForget: removed %s\n", ssid);
}

void PLAT_wifiConnect(char *ssid, WifiSecurityType sec)
{
	PLAT_wifiConnectPass(ssid, sec, NULL);
}

void PLAT_wifiConnectPass(const char *ssid, WifiSecurityType sec, const char* pass)
{
	if (!CFG_getWifi()) {
		wifilog("PLAT_wifiConnectPass: wifi is currently disabled.\n");
		return;
	}

	if (ssid == NULL) {
		system(NMCLI " dev disconnect " WIFI_INTERFACE " >/dev/null 2>&1");
		return;
	}

	for (int i = 0; ssid[i]; i++) {
		if (ssid[i] == '\n' || ssid[i] == '\r') {
			LOG_error("PLAT_wifiConnectPass: SSID contains invalid characters\n");
			return;
		}
	}

	char quoted_ssid[SSID_MAX * 5];
	char quoted_pass[SSID_MAX * 5];
	char cmd[1024];
	wifi_shell_quote(quoted_ssid, ssid, sizeof(quoted_ssid));

	if (pass && pass[0]) {
		// WPA allows 63 characters, or 64 hex digits
		if (strlen(pass) > 64) {
			LOG_error("PLAT_wifiConnectPass: password too long\n");
			return;
		}
		wifi_shell_quote(quoted_pass, pass, sizeof(quoted_pass));
		// Replace any saved profile so a changed password takes effect.
		snprintf(cmd, sizeof(cmd), NMCLI " con delete id %s >/dev/null 2>&1", quoted_ssid);
		system(cmd);
		snprintf(cmd, sizeof(cmd), NMCLI " --wait 15 dev wifi connect %s password %s ifname " WIFI_INTERFACE " >/dev/null 2>&1", quoted_ssid, quoted_pass);
	}
	else if (PLAT_wifiHasCredentials((char *)ssid, sec)) {
		snprintf(cmd, sizeof(cmd), NMCLI " --wait 15 con up id %s >/dev/null 2>&1", quoted_ssid);
	}
	else {
		snprintf(cmd, sizeof(cmd), NMCLI " --wait 15 dev wifi connect %s ifname " WIFI_INTERFACE " >/dev/null 2>&1", quoted_ssid);
	}

	if (system(cmd) != 0)
		LOG_error("PLAT_wifiConnectPass: failed to connect to %s\n", ssid);
}

void PLAT_wifiDisconnect()
{
	PLAT_wifiConnectPass(NULL, SECURITY_WPA2_PSK, NULL);
}

bool PLAT_wifiDiagnosticsEnabled()
{
	return CFG_getWifiDiagnostics();
}

void PLAT_wifiDiagnosticsEnable(bool on)
{
	CFG_setWifiDiagnostics(on);
}
