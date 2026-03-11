cmake_minimum_required(VERSION 3.14)
project(Prism LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ── OpenFHE ───────────────────────────────────────────────────────────────────
# Set OpenFHE_DIR to your OpenFHE build directory, e.g.:
#   cmake -DOpenFHE_DIR=/path/to/openfhe-development/build ..
if(NOT DEFINED OpenFHE_DIR)
    set(OpenFHE_DIR "" CACHE PATH "Path to OpenFHE build directory")
endif()
find_package(OpenFHE REQUIRED)

include_directories(${OpenFHE_INCLUDE_DIRS})

# ── hnswlib (header-only, bundled in third_party/) ───────────────────────────
include_directories(${CMAKE_SOURCE_DIR}/third_party)

# ── Source include paths ──────────────────────────────────────────────────────
include_directories(${CMAKE_SOURCE_DIR}/src/common)
include_directories(${CMAKE_SOURCE_DIR}/src/prism)
include_directories(${CMAKE_SOURCE_DIR}/src/fphc_baseline)

# ── OpenFHE link targets ──────────────────────────────────────────────────────
set(OPENFHE_LIBS OPENFHEpke OPENFHEcore OPENFHEbinfhe)

# ── Common utilities ──────────────────────────────────────────────────────────
add_library(prism_utils
    src/common/fhe_utils.cpp
    src/common/data_generator.cpp
    src/common/evaluation.cpp
)
target_link_libraries(prism_utils ${OPENFHE_LIBS})

# ══════════════════════════════════════════════════════════════════════════════
#  FPHC Baseline  —  Linear-scan protocol (Son et al., ASIACRYPT 2024)
#  Reference: "Doubly Efficient Fuzzy PSI for High-dimensional Data"
# ══════════════════════════════════════════════════════════════════════════════
add_executable(fphc_baseline
    src/fphc_baseline/main_baseline.cpp
    src/fphc_baseline/fphe_protocol.cpp
)
target_link_libraries(fphc_baseline prism_utils ${OPENFHE_LIBS})

# ══════════════════════════════════════════════════════════════════════════════
#  Prism-K  —  Spherical K-means routing + column-wise batch FHE
#
#  Protocol:  Π^{K-means}_{Prism}
#  Receiver routes query to T nearest K-means clusters (O(K·d) plaintext ops),
#  all candidates from selected buckets are packed into one CKKS ciphertext.
#  GroupEvalSum computes all inner products with ⌈log₂ d⌉ rotations at zero
#  extra multiplicative depth.  multDepth = 25, ciphertext ≈ 54 MB.
# ══════════════════════════════════════════════════════════════════════════════
add_executable(prism_kmeans
    src/prism/prism_kmeans_main.cpp
    src/prism/Construction.cpp
    src/prism/Receiver.cpp
    src/prism/Sender.cpp
)
target_link_libraries(prism_kmeans ${OPENFHE_LIBS})

# ══════════════════════════════════════════════════════════════════════════════
#  Prism-H  —  HNSW graph routing + column-wise batch FHE
#
#  Protocol:  Π^{HNSW}_{Prism}
#  Receiver traverses the public HNSW graph (O(log N_s)) to retrieve ef
#  approximate nearest neighbours; same FHE core as Prism-K.
#  Supports dynamic database insertion without re-indexing.
# ══════════════════════════════════════════════════════════════════════════════
add_executable(prism_hnsw
    src/prism/prism_hnsw_main.cpp
    src/prism/Construction.cpp
    src/prism/Receiver.cpp
    src/prism/Sender.cpp
)
target_link_libraries(prism_hnsw ${OPENFHE_LIBS})
