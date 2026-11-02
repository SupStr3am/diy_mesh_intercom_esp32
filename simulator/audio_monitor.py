"""Plays what the simulated devices output on the PC's headphones/speakers."""

import io
import os
import tempfile
import threading
import time
import wave

try:
    import winsound
except ImportError:  # not on Windows
    winsound = None

SAMPLE_RATE = 24_000
MONITOR_OFF = "Off"
MONITOR_ALL = "All devices"
MIN_CHUNK_SECONDS = 0.25
MAX_WAIT_SECONDS = 0.12


def mix_streams(streams):
    """Sums 16-bit little endian mono streams sample by sample, with clipping."""
    import array

    arrays = []
    for stream in streams:
        samples = array.array("h")
        samples.frombytes(bytes(stream[: len(stream) // 2 * 2]))
        arrays.append(samples)
    if not arrays:
        return b""
    mixed = array.array("h", bytes(max(len(a) for a in arrays) * 2))
    for samples in arrays:
        for index, sample in enumerate(samples):
            mixed[index] = max(-32768, min(32767, mixed[index] + sample))
    return mixed.tobytes()


def wav_bytes(pcm, sample_rate=SAMPLE_RATE):
    output = io.BytesIO()
    with wave.open(output, "wb") as wav_file:
        wav_file.setnchannels(1)
        wav_file.setsampwidth(2)
        wav_file.setframerate(sample_rate)
        wav_file.writeframes(pcm)
    return output.getvalue()


class AudioMonitor:
    """Collects the audio a device plays (or all devices) and plays it in short chunks."""

    def __init__(self):
        self.target = MONITOR_OFF
        self._buffers = {}
        self._last_append = 0.0
        self._lock = threading.Lock()
        self._stop = threading.Event()
        self._directory = tempfile.TemporaryDirectory(prefix="intercom_sim_")
        self._thread = threading.Thread(target=self._run, daemon=True)
        self._thread.start()

    def set_target(self, target):
        with self._lock:
            self.target = target
            self._buffers = {}

    def hear(self, device_name, pcm):
        with self._lock:
            if self.target == MONITOR_OFF or self.target not in (MONITOR_ALL, device_name):
                return
            self._buffers.setdefault(device_name, bytearray()).extend(pcm)
            self._last_append = time.monotonic()

    def _take(self):
        with self._lock:
            if not self._buffers:
                return None
            longest = max(len(buffer) for buffer in self._buffers.values())
            enough = longest >= MIN_CHUNK_SECONDS * SAMPLE_RATE * 2
            idle = time.monotonic() - self._last_append >= MAX_WAIT_SECONDS
            if not (enough or idle):
                return None
            streams = list(self._buffers.values())
            self._buffers = {}
        return mix_streams(streams)

    def _run(self):
        slot = 0
        while not self._stop.is_set():
            pcm = self._take()
            if not pcm or winsound is None:
                time.sleep(0.03)
                continue
            slot ^= 1
            path = os.path.join(self._directory.name, f"monitor{slot}.wav")
            with open(path, "wb") as wav_file:
                wav_file.write(wav_bytes(pcm))
            winsound.PlaySound(path, winsound.SND_FILENAME)  # blocks until the chunk is played

    def stop(self):
        self._stop.set()
        self._thread.join(timeout=2)
        try:
            self._directory.cleanup()
        except OSError:
            pass
