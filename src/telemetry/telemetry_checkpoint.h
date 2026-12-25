// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "telemetry_report.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace livekit::telemetry {

// The atomic append temporarily retains both old and new manifests. Callers
// reserving global history space must include this bound before pruning.
inline constexpr std::size_t kTelemetryCheckpointMaximumManifestBytes = 1024 * 1024;

struct TelemetryCheckpointStatus {
    bool valid = false;
    bool session_complete = false;
    std::string reason;
    std::string anonymous_session_id;
    std::string process_run_id;
    std::uint64_t session_generation = 0;
    std::uint64_t last_committed_revision = 0;
    std::uint64_t segment_count = 0;
    std::uint64_t record_count = 0;
    std::uint64_t size_bytes = 0;
    std::int64_t created_utc_ms = 0;
    std::uint64_t pruned_records = 0;
    std::uint64_t pruned_segments = 0;
    std::int64_t pruned_through_utc_ms = 0;
    std::uint64_t missing_revisions = 0;
    std::uint64_t missing_ranges_omitted = 0;
    std::int64_t first_retained_source_utc_ms = 0;
    std::int64_t last_retained_source_utc_ms = 0;
    std::uint64_t orphan_files = 0;
    std::uint64_t orphan_bytes = 0;
    std::optional<TelemetryCheckpointFailure> failure;
};

// Operation-owned cancellation. A successful manifest replacement is the
// commit boundary; abandoning afterward never deletes or rolls back it.
struct TelemetryCheckpointControl {
    std::atomic<bool> abandoned{false};
    bool Stopped() const noexcept { return abandoned.load(std::memory_order_acquire); }
    void BeforeManifest() const { if (before_manifest_) before_manifest_(); }
    void AfterManifest() const { if (after_manifest_) after_manifest_(); }
private:
    friend struct TelemetryHistoryStoreInspectionAccess;
    std::function<void()> before_manifest_;
    std::function<void()> after_manifest_;
};

struct TelemetryCheckpointResult {
    bool success = false;
    bool manifest_replaced = false;
    std::string reason;
    std::filesystem::path report_directory;
    TelemetryCheckpointStatus status;
};

class TelemetryCheckpointReadLease final {
public:
    explicit TelemetryCheckpointReadLease(
        const std::filesystem::path& report_directory);
    ~TelemetryCheckpointReadLease();
    TelemetryCheckpointReadLease(const TelemetryCheckpointReadLease&) = delete;
    TelemetryCheckpointReadLease& operator=(
        const TelemetryCheckpointReadLease&) = delete;
    bool acquired() const noexcept;

private:
    void* handle_ = nullptr;
    bool acquired_ = false;
};

class TelemetryRunLease final {
public:
    TelemetryRunLease(const std::filesystem::path& root,
                      std::string_view process_run_id);
    ~TelemetryRunLease();
    TelemetryRunLease(const TelemetryRunLease&) = delete;
    TelemetryRunLease& operator=(const TelemetryRunLease&) = delete;
    bool acquired() const noexcept;

private:
    std::filesystem::path path_;
    std::filesystem::path norm_root_;
    std::string run_id_;
    void* handle_ = nullptr;
    int fd_ = -1;
    bool acquired_ = false;
};

bool IsTelemetryRunActive(const std::filesystem::path& root,
                          std::string_view process_run_id);

TelemetryCheckpointRecord MakeTelemetryCheckpointRecord(
    const SafeTelemetryRecord& record, bool include_pipeline = true);

struct TelemetryCheckpointVerifiedSegment {
    std::string file;
    std::uint64_t size_bytes = 0;
};

struct TelemetryCheckpointVerifiedState {
    std::string anonymous_session_id;
    std::string process_run_id;
    std::array<std::uint8_t, 32> manifest_sha256{};
    std::size_t manifest_size = 0;
    std::vector<TelemetryCheckpointVerifiedSegment> segments;
    TelemetryCheckpointStatus status;
};

bool TryVerifyTelemetryCheckpointFromState(
    const std::filesystem::path& report_directory,
    const TelemetryCheckpointVerifiedState& verified_state);

bool CaptureVerifiedTelemetryCheckpointState(
    const std::filesystem::path& report_directory,
    const TelemetryCheckpointStatus& status,
    TelemetryCheckpointVerifiedState* verified_state);

TelemetryCheckpointStatus InspectTelemetryCheckpoint(
    const std::filesystem::path& report_directory,
    TelemetryCheckpointWork* work = nullptr);

TelemetryCheckpointResult AppendTelemetryCheckpoint(
    const std::filesystem::path& root,
    std::string_view anonymous_session_id,
    const std::vector<TelemetryCheckpointRecord>& records,
    std::uint64_t maximum_report_bytes = 64ull * 1024ull * 1024ull,
    std::string_view process_run_id = {},
    std::uint64_t maximum_history_bytes = 100ull * 1024ull * 1024ull,
    const TelemetryCheckpointControl* control = nullptr,
    TelemetryCheckpointWork* work = nullptr);
TelemetryCheckpointResult AppendTelemetryCheckpoint(
    const std::filesystem::path& root,
    std::string_view anonymous_session_id,
    const std::vector<TelemetryCheckpointRecord>& records,
    std::uint64_t maximum_report_bytes,
    std::string_view process_run_id,
    std::uint64_t maximum_history_bytes,
    const TelemetryCheckpointControl* control,
    TelemetryCheckpointWork* work,
    TelemetryCheckpointVerifiedState* verified_state);
TelemetryCheckpointResult AppendTelemetryCheckpoint(
    const std::filesystem::path& root,
    const std::vector<SafeTelemetryRecordPtr>& records,
    std::uint64_t maximum_report_bytes = 64ull * 1024ull * 1024ull);
bool RemoveTelemetryCheckpoint(const std::filesystem::path& report_directory);
bool PruneTelemetryCheckpointOrphans(
    const std::filesystem::path& report_directory);
std::uint64_t TelemetryCheckpointArtifactBytes(
    const std::filesystem::path& report_directory);
bool DiscardCorruptTelemetryCheckpointArtifacts(
    const std::filesystem::path& report_directory);
// Retired managed reports participate in quota accounting only.
bool IsRetiredTelemetryDirectory(std::string_view name) noexcept;
std::optional<std::uint64_t> TelemetryHistoryOwnedBytes(
    const std::filesystem::path& root);
bool PersistTelemetryLossRanges(
    const std::filesystem::path& root,
    const std::vector<TelemetryLossRange>& losses,
    std::uint64_t maximum_history_bytes = 100ull * 1024ull * 1024ull);
bool ClearTelemetryLossSummary(const std::filesystem::path& root);

} // namespace livekit::telemetry
