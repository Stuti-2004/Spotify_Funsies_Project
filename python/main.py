
import time
import io
import threading

import requests
import spotipy

from spotipy.oauth2 import SpotifyOAuth
from spotipy.exceptions import SpotifyException

from PIL import Image
from flask import Flask, jsonify, request

import config


# ==========================================
# 1. SPOTIFY AUTHENTICATION
# ==========================================

auth_manager = SpotifyOAuth(
    client_id=config.CLIENT_ID,
    client_secret=config.CLIENT_SECRET,
    redirect_uri=config.REDIRECT_URI,
    scope=config.SPOTIFY_SCOPE
)

sp = spotipy.Spotify(
    auth_manager=auth_manager
)


# ==========================================
# 2. FLASK SERVER
# ==========================================

app = Flask(__name__)

spotify_data = {
    "is_playing": False,
    "track": "",
    "artist": "",
    "album": "",
    "progress_ms": 0,
    "duration_ms": 0,
    "artwork": ""
}

data_lock = threading.Lock()


# ==========================================
# 3. ARTWORK PROCESSING
# ==========================================

def get_artwork_bitmap(image_url):

    if not image_url:
        return ""

    try:

        response = requests.get(
            image_url,
            timeout=10
        )

        response.raise_for_status()

        image = Image.open(
            io.BytesIO(response.content)
        )

        # Resize artwork to 24 x 24 pixels
        image = image.convert("RGB")

        image = image.resize(
            (
                config.ARTWORK_WIDTH,
                config.ARTWORK_HEIGHT
            )
        )

        # Convert to monochrome
        image = image.convert("1")

        # Convert to raw bitmap bytes
        bitmap = image.tobytes()

        # Convert to hexadecimal for JSON
        return bitmap.hex()

    except Exception as e:

        print("Artwork processing error:", e)

        return ""


# ==========================================
# 4. SPOTIFY DATA RETRIEVAL
# ==========================================

def update_spotify_data():

    global spotify_data

    previous_track_id = None

    while True:

        try:

            playback = sp.current_user_playing_track()

            # ----------------------------------
            # No active playback
            # ----------------------------------

            if playback is None or playback.get("item") is None:

                with data_lock:

                    spotify_data = {
                        "is_playing": False,
                        "track": "",
                        "artist": "",
                        "album": "",
                        "progress_ms": 0,
                        "duration_ms": 0,
                        "artwork": ""
                    }

                previous_track_id = None

                time.sleep(config.SPOTIFY_POLL_INTERVAL)

                continue

            # ----------------------------------
            # Extract track information
            # ----------------------------------

            track = playback["item"]

            track_id = track.get("id")

            track_name = track.get("name", "")

            artist_name = ", ".join(
                artist["name"]
                for artist in track.get("artists", [])
            )

            album = track.get("album") or {}

            album_name = album.get("name", "")

            is_playing = playback.get("is_playing", False)

            progress_ms = playback.get("progress_ms") or 0

            duration_ms = track.get("duration_ms") or 0

            # ----------------------------------
            # Retrieve album artwork
            # ----------------------------------

            with data_lock:
                cached_artwork = spotify_data["artwork"]

            track_changed = track_id != previous_track_id

            if track_changed or not cached_artwork:

                images = album.get("images", [])

                artwork_url = (
                    images[0]["url"]
                    if images
                    else None
                )

                artwork = get_artwork_bitmap(artwork_url)

                previous_track_id = track_id

            else:

                artwork = cached_artwork

            # ----------------------------------
            # Update shared Spotify information
            # ----------------------------------

            with data_lock:

                spotify_data = {
                    "is_playing": is_playing,
                    "track": track_name,
                    "artist": artist_name,
                    "album": album_name,
                    "progress_ms": progress_ms,
                    "duration_ms": duration_ms,
                    "artwork": artwork
                }

            # Print only when the track changes
            if track_changed:

                print(
                    f"Now playing: {track_name} - {artist_name}"
                )

        except Exception as e:

            print("Spotify update error:", e)

        time.sleep(config.SPOTIFY_POLL_INTERVAL)


# ==========================================
# 5. ESP32 SPOTIFY DATA ENDPOINT
# ==========================================

@app.route("/spotify", methods=["GET"])
def get_spotify_data():

    with data_lock:

        return jsonify(spotify_data)


# ==========================================
# 6. SPOTIFY PLAYBACK CONTROL
# ==========================================


@app.route("/command", methods=["POST"])
def spotify_command():

    data = request.get_json(silent=True) or {}
    command = data.get("command")

    print(f"Received command: {command}")

    if command not in ["toggle", "next", "previous"]:
        return jsonify({
            "status": "error",
            "message": "Unknown command"
        }), 400

    try:

        playback = sp.current_playback()

        if playback is None or playback.get("device") is None:
            return jsonify({
                "status": "error",
                "message": "No active Spotify device."
            }), 409

        device_id = playback["device"].get("id")

        if command == "toggle":

            if playback.get("is_playing"):
                sp.pause_playback(device_id=device_id)
                action = "paused"

            else:
                sp.start_playback(device_id=device_id)
                action = "resumed"

        elif command == "next":

            sp.next_track(device_id=device_id)
            action = "next"

        elif command == "previous":

            sp.previous_track(device_id=device_id)
            action = "previous"

        print(f"Spotify command successful: {action}")

        return jsonify({
            "status": "success",
            "action": action
        }), 200

    except SpotifyException as e:

        print("Spotify command error:", e)

        return jsonify({
            "status": "error",
            "message": str(e)
        }), getattr(e, "http_status", 500)

    except Exception as e:

        print("Unexpected command error:", e)

        return jsonify({
            "status": "error",
            "message": str(e)
        }), 500


# ==========================================
# 7. HOME ENDPOINT
# ==========================================

@app.route("/", methods=["GET"])
def home():

    return "Spotify Vinyl Player API is running!"


# ==========================================
# 8. MAIN PROGRAM
# ==========================================

if __name__ == "__main__":

    print("Starting Spotify Vinyl Player...")

    # Start Spotify polling in background
    spotify_thread = threading.Thread(
        target=update_spotify_data,
        daemon=True
    )

    spotify_thread.start()

    # Start Flask server
    app.run(
        host=config.SERVER_HOST,
        port=config.SERVER_PORT,
        debug=False,
        use_reloader=False
    )
