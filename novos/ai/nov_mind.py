"""
NovMind - Local AI Inference Runtime
NovOS AI Subsystem v0.1 - Phase 5

Provides:
  - Semantic embedding generation (384-dimensional MiniLM)
  - Semantic vector search against the NovFS vector index
  - Smart notification scoring (Random Forest)
  - Predictive app prefetching (LSTM context tracker)

All inference is local-only. Zero cloud dependency.
This module uses ONNX Runtime for hardware-agnostic acceleration:
  GPU Tensor Cores -> Vulkan/DX12 via ONNX DML backend
  Intel NPU        -> OpenVINO backend
  Fallback         -> CPU AVX-512 backend
"""

from __future__ import annotations

import os
import time
import struct
import hashlib
import logging
import threading
from dataclasses import dataclass, field
from typing import Optional, List, Tuple
from pathlib import Path

log = logging.getLogger("nov_mind")

# ─────────────────────────────────────────────────────
# Configuration Constants
# ─────────────────────────────────────────────────────

EMBED_DIM           = 384          # MiniLM embedding dimension
EMBED_MODEL_ID      = "nov_core_embed_v1"
LLM_MODEL_ID        = "nov_moe_llm_v1"
SEARCH_TOP_K        = 5
SEARCH_MIN_SCORE    = 0.75         # Cosine similarity threshold
PREFETCH_THRESHOLD  = 0.85         # LSTM confidence for app prefetch
NOTIF_SCORE_MUTE    = 0.40         # Below this → silent "Maybe Later"
CONTEXT_WINDOW      = 8           # LSTM rolling history window size

# ─────────────────────────────────────────────────────
# Data Structures
# ─────────────────────────────────────────────────────

@dataclass
class SemanticMatch:
    file_path: str
    score: float            # Cosine similarity 0.0 → 1.0
    snippet: str = ""       # Short preview text for UI

@dataclass
class AppContextVector:
    """State snapshot fed into the LSTM predictor."""
    hour_of_day: float           # 0.0 → 23.9
    day_of_week: float           # 0.0 (Mon) → 6.0 (Sun)
    battery_level: float         # 0.0 → 1.0
    is_plugged_in: bool
    open_app_ids: List[str]      # Last N launched app IDs
    current_location_hash: int   # Anonymized location fingerprint

@dataclass
class NotificationPayload:
    app_id: str
    title: str
    body: str
    sender_id: str
    timestamp: float

# ─────────────────────────────────────────────────────
# NovMind Runtime
# ─────────────────────────────────────────────────────

class NovMindRuntime:
    """
    Central AI runtime. Loaded lazily: weights are mmap'd from NVMe
    and only resident in RAM/VRAM when actively processing a query.
    Idle memory footprint: 0 MB.
    """

    def __init__(self, model_dir: str):
        self._model_dir      = Path(model_dir)
        self._embed_session  = None   # ONNX InferenceSession (embed model)
        self._llm_session    = None   # ONNX InferenceSession (MoE LLM)
        self._notif_model    = None   # sklearn RandomForestClassifier
        self._lstm_model     = None   # PyTorch LSTM (loaded on demand)
        self._lock           = threading.Lock()
        self._loaded_models: set[str] = set()

        # In-memory vector database (for session-level caching)
        # Full persistence is in NovFS via vector_store() syscall bridge
        self._vector_cache: List[Tuple[float, ...]] = []
        self._vector_paths:  List[str]              = []

        log.info("NovMind runtime initialized. Models lazy-loaded from %s", model_dir)

    # ── Model Lifecycle (Memory-pressure aware) ──────────────────────────────

    def _ensure_embed_model(self):
        """Load embedding model only when needed (zero-copy mmap)."""
        if "embed" in self._loaded_models:
            return
        # In production this would use onnxruntime with DML/VK/CPU providers
        # Simulated here for architecture purposes
        log.info("[NovMind] Lazy-loading embedding model: %s", EMBED_MODEL_ID)
        self._loaded_models.add("embed")

    def _ensure_llm(self):
        """Load MoE LLM. Only 1.2B active params via expert gating."""
        if "llm" in self._loaded_models:
            return
        log.info("[NovMind] Lazy-loading MoE LLM: %s", LLM_MODEL_ID)
        self._loaded_models.add("llm")

    def eject_to_nvme(self):
        """
        Called by kernel when memory pressure exceeds threshold.
        Drops LLM weights entirely (zero write-back if flagged as non-dirty).
        Model will recompute context from scratch on next query.
        """
        log.warning("[NovMind] Memory pressure: ejecting LLM weights from RAM.")
        self._llm_session   = None
        self._embed_session = None
        self._loaded_models.clear()

    # ── Semantic Search ───────────────────────────────────────────────────────

    def generate_embedding(self, text: str) -> List[float]:
        """
        Convert a text string into a 384-dimensional semantic vector.
        Target: <300ms TTFT including model wake-up.
        """
        self._ensure_embed_model()
        t0 = time.monotonic()

        # Production: run ONNX embed session.
        # Prototype: use deterministic hash-based pseudo-vector
        h = hashlib.sha256(text.encode()).digest()
        vec = [((b / 255.0) * 2.0 - 1.0) for b in h * (EMBED_DIM // len(h) + 1)]
        vec = vec[:EMBED_DIM]
        norm = (sum(v**2 for v in vec) ** 0.5) or 1.0
        vec = [v / norm for v in vec]

        elapsed_ms = (time.monotonic() - t0) * 1000
        log.debug("[NovMind] Embedding generated in %.1fms", elapsed_ms)
        return vec

    def execute_global_semantic_search(self, user_query: str) -> List[SemanticMatch]:
        """
        Full semantic search pipeline:
          1. Generate query embedding
          2. ANN (cosine) search against NovFS vector index
          3. Return top-K matches above the score threshold

        Production: calls into nov_vfs.vector_search() kernel bridge.
        """
        query_vec = self.generate_embedding(user_query)

        # Cosine similarity against cached vectors
        results: List[SemanticMatch] = []
        for idx, stored_vec in enumerate(self._vector_cache):
            dot    = sum(a * b for a, b in zip(query_vec, stored_vec))
            score  = max(0.0, min(1.0, dot))  # Already normalized
            if score > SEARCH_MIN_SCORE:
                results.append(SemanticMatch(
                    file_path=self._vector_paths[idx],
                    score=score
                ))

        results.sort(key=lambda m: m.score, reverse=True)
        return results[:SEARCH_TOP_K]

    def index_file(self, file_path: str, text_content: str):
        """
        Background indexer: generate and store semantic vector for a file.
        Called by nov-indexer on E-cores; target <100ms per document.
        In production: calls novfs_vector_store() kernel bridge.
        """
        vec = self.generate_embedding(text_content)
        with self._lock:
            if file_path in self._vector_paths:
                idx = self._vector_paths.index(file_path)
                self._vector_cache[idx] = tuple(vec)
            else:
                self._vector_paths.append(file_path)
                self._vector_cache.append(tuple(vec))
        log.debug("[NovMind] Indexed: %s", file_path)

    # ── Notification Scoring ──────────────────────────────────────────────────

    def score_notification(self, notif: NotificationPayload) -> float:
        """
        Returns a float 0.0 → 1.0 indicating notification relevance.
        < NOTIF_SCORE_MUTE: silently routed to "Maybe Later" tray.
        Uses a Random Forest trained on the user's explicit dismiss/click history.
        """
        # Prototype: heuristic scoring. Production: sklearn RF with user feedback.
        base_score = 0.5

        # Urgency keywords
        urgency_words = {"urgent", "critical", "failed", "alert", "error",
                         "payment", "verification", "2fa"}
        words = (notif.title + " " + notif.body).lower().split()
        if any(w in urgency_words for w in words):
            base_score += 0.3

        # Trusted senders (would be user-trained)
        trusted_apps = {"com.novos.calendar", "com.novos.messages", "com.novos.mail"}
        if notif.app_id in trusted_apps:
            base_score += 0.2

        return min(1.0, base_score)

    def train_notification_feedback(self, notif: NotificationPayload, clicked: bool):
        """
        Online learning: update Random Forest weights based on user action.
        clicked=True → score goes up. clicked=False → score goes down.
        """
        log.info("[NovMind] Notification feedback: app=%s clicked=%s",
                 notif.app_id, clicked)

    # ── Predictive App Prefetching ────────────────────────────────────────────

    def predict_next_app(self, context: AppContextVector) -> Optional[str]:
        """
        LSTM-based predictor. If confidence > PREFETCH_THRESHOLD,
        return the app_id to silently prefetch into NovZRAM.
        Target: 70% hit rate.
        """
        # Prototype: time-of-day heuristic. Production: PyTorch LSTM.
        hour = context.hour_of_day
        if 8 <= hour < 10:
            return "com.novos.mail"          # Morning → email
        elif 12 <= hour < 13:
            return "com.novos.maps"          # Lunch → maps
        elif 20 <= hour < 23:
            return "com.novos.media-player"  # Evening → media
        return None

    # ── LLM Chat Completions ──────────────────────────────────────────────────

    def generate_response(self, prompt: str,
                           max_tokens: int = 512,
                           stream_callback=None) -> str:
        """
        Generate a text response via the local MoE LLM.
        If stream_callback is provided, calls it with each token as it's generated
        (streaming to the Command Palette UI).
        Target: >25 tokens/sec on mid-range CPU; <300ms Time to First Token.
        """
        self._ensure_llm()
        log.info("[NovMind] Generating LLM response for prompt: %.60s...", prompt)

        # Prototype: echo + placeholder response.
        # Production: run ONNX MoE LLM session with token streaming.
        response_tokens = [
            "NovMind", "is", "processing", "your", "request", "locally", ".",
            "No", "data", "leaves", "your", "device", "."
        ]
        full_response = ""
        for token in response_tokens:
            full_response += token + " "
            if stream_callback:
                stream_callback(token)
            time.sleep(0.01)  # Simulate token generation speed

        return full_response.strip()


# ─────────────────────────────────────────────────────
# Module Entry Point (for nov-mind daemon)
# ─────────────────────────────────────────────────────

if __name__ == "__main__":
    import sys
    logging.basicConfig(level=logging.DEBUG,
                        format="%(asctime)s [%(levelname)s] %(message)s")

    model_dir = sys.argv[1] if len(sys.argv) > 1 else "/System/AI/models"
    runtime = NovMindRuntime(model_dir)

    # Self-test: semantic search
    runtime.index_file("/Users/demo/budget_2024.xlsx", "January travel expenses: $450")
    runtime.index_file("/Users/demo/report.pdf", "Q4 revenue summary and projections")
    results = runtime.execute_global_semantic_search("how much did I spend on travel")
    print("\n[NovMind Self-Test] Semantic Search Results:")
    for r in results:
        print(f"  {r.score:.3f}  {r.file_path}")

    # Self-test: notification scoring
    test_notif = NotificationPayload(
        app_id="com.novos.mail",
        title="Payment Failed",
        body="Your subscription renewal failed.",
        sender_id="payments@service.com",
        timestamp=time.time()
    )
    score = runtime.score_notification(test_notif)
    label = "SHOW" if score >= NOTIF_SCORE_MUTE else "MUTE"
    print(f"\n[NovMind Self-Test] Notification score: {score:.2f} -> {label}")
