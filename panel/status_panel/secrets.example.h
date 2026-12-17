// Optional: Wi-Fi for getting the time when the laptop is not connected.
// 1. Copy this file to secrets.h (same folder).
// 2. Fill in your network (for example your phone hotspot). It must be 2.4 GHz.
// secrets.h is in .gitignore, so it is never uploaded to GitHub.
// The password is stored on the board itself; anyone with the board could read it.
#define WIFI_SSID "your-hotspot-name"
#define WIFI_PASS "your-hotspot-password"
// Optional: free key from exchangerate-api.com for the dollar screen. Only the key itself,
// not the whole web address (it is the part between /v6/ and /latest in their example link).
#define RATE_API_KEY "your-key"
