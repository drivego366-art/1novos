# TASK 4: LOCAL AI SUBSYSTEM

## 1. ARCHITECTURE DECISION
**AI Core: NovMind (Local-Only AI Engine)**
NovOS embeds a highly optimized, fully local AI runtime (`nov_infer_runtime`) at the OS level (Features 46, 54). NovMind is built around a lightweight Mixture-of-Experts (MoE) LLM, heavily quantized to INT4. 

**Justification:**
- An MoE architecture (e.g., 7B parameters total, but only 1.2B active during inference) strikes the perfect balance between high reasoning capability and strict hardware limits.
- **Privacy-First (Feature 46):** By guaranteeing no cloud dependency, the OS can safely index sensitive emails, bank statements, and private photos without risking exfiltration. A local-first design is a core selling point to power users and enterprises.

## 2. TECHNICAL SPEC
**Model Specs & Consumer Hardware (Feature 46)**
- **Model Sizes:** Base OS model is an INT4 2x3B MoE model (Language) and a 33M parameter MiniLM variant (Embeddings).
- **Hardware Agnostic:** `nov_infer_runtime` abstracts the hardware. It uses DirectML/Vulkan to target GPU Tensor Cores, Intel NPU, or Apple Neural Engine. If no accelerator is present, it heavily leverages CPU AVX-512.
- **Lazy Loading Strategy:** The multi-GB weights reside on the NVMe drive. Using zero-copy memory mapping (`mmap`), chunks of the model are streamed into RAM/VRAM only when a prompt is issued. Idle memory footprint is 0MB.

**Semantic Search & File Indexing (Feature 55, 53)**
- A dedicated E-core background thread (the `nov-indexer`) converts text from documents, images (via OCR), and audio into 384-dimensional semantic vectors.
- These vectors are stored in a native on-disk vector database built into NovFS.
- When searching via the Command Palette (Feature 32), instead of doing lexical matching for "budget_2024.xlsx", the user can search "how much did I spend last month on travel?" and the OS returns the relevant rows of the spreadsheet matching the semantic vector.

**Predictive App & Organization (Feature 52)**
- An LSTM (Long Short-Term Memory) network monitors the Global History Timeline (Feature 40).
- It tracks contextual state vectors (Time of Day, Day of Week, Battery Level, Current Location, Open Apps).
- When the probability of the user opening Slack, for example, exceeds 85%, the kernel silently prefetches Slack's binaries into the NovZRAM cache, making the launch feel instantaneous.

**Smart Notification Filter (Feature 50)**
- A lightweight Random Forest classifier runs locally to score every incoming notification (0.0 to 1.0).
- Explicit dismissals train the model downward; clicks train it upward. Notifications scoring < 0.4 are silently grouped in a hidden "Maybe Later" tray, saving focus time.

## 3. PSEUDOCODE / DATA STRUCTURES
```python
# Semantic Search Execution Flow
def execute_global_semantic_search(user_query_str):
    # 1. Awake NPU / Tiny Embedding Model
    query_vector = nov_infer.generate_embedding(
        prompt=user_query_str, 
        model_id="nov_core_embed_v1"
    )
    
    # 2. Fast O(log N) ANN (Approximate Nearest Neighbor) Search 
    # Directly reading from NVMe-mapped NovFS vector index
    top_matches = nov_vfs.vector_search(
        index="user_fs_global", 
        target_vector=query_vector, 
        k=5, 
        distance_metric="cosine"
    )
    
    return [match.file_path for match in top_matches if match.score > 0.75]
```

## 4. PERFORMANCE TARGETS
- **Time to First Token (TTFT):** < 300ms from hotkey press to UI rendering the first word of the AI's response.
- **Inference Speed:** > 25 tokens/second on an average mid-range CPU without a discrete GPU.
- **Semantic Indexing:** < 100ms per document; completely imperceptible as an E-core background task.
- **Predictive Launch Hit Rate:** Target 70% accuracy on app predictions. 

## 5. RISKS + MITIGATIONS
- **Risk:** High LLM RAM usage crowding out gaming or heavy developer tools.
  - *Mitigation:* The `nov_infer_runtime` runs with an ejectable memory allocation flag. If the kernel senses memory pressure from a foreground app (like a game or compiler), the LLM context is instantly purged from RAM to NVMe swap. AI responds slightly slower on the next query instead of crashing the user's game.

## 6. DEPENDENCIES
- **Filesystem (Task 2):** Semantic search relies on NovFS metadata extensions to store vector data alongside file inodes.
- **Privacy Model (Task 5):** The AI must respect the app-level sandbox permissions; if an app denies screen recording, the AI cannot "see" that app's window for context.
