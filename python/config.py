
import os

# ==========================================
# SPOTIFY DEVELOPER APPLICATION
# ==========================================

CLIENT_ID = ""
CLIENT_SECRET = ""

# OAuth redirect URI configured in Spotify Developer Dashboard
REDIRECT_URI = "http://127.0.0.1:8888/callback"

# Permissions required to read currently playing track

SPOTIFY_SCOPE = (
    "user-read-currently-playing "
    "user-read-playback-state "
    "user-modify-playback-state"
)


# ==========================================
# FLASK SERVER CONFIGURATION
# ==========================================

# 0.0.0.0 allows your ESP32 to access the server
SERVER_HOST = "0.0.0.0"

SERVER_PORT = 5000


# ==========================================
# DISPLAY CONFIGURATION
# ==========================================

ARTWORK_WIDTH = 24
ARTWORK_HEIGHT = 24

# How often Python checks Spotify for updates
SPOTIFY_POLL_INTERVAL = 5
