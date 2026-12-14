#pragma once

#include <filesystem>

namespace svp::builder {

// Private scratch for the two ordered, local package tasks. Not a committed
// task result. A resumed publication can always rebuild from verified staging.
class PackageDraft {
 public:
  explicit PackageDraft(std::filesystem::path journal_root);
  PackageDraft(const PackageDraft&) = delete;
  PackageDraft& operator=(const PackageDraft&) = delete;
  ~PackageDraft();

  bool prepare(const std::filesystem::path& output, const std::filesystem::path& staging);
  void published();
  // Removes a draft that must never be published (it failed validation).
  void discard();
  const std::filesystem::path& path() const { return path_; }

 private:
  std::filesystem::path journal_root_;
  std::filesystem::path path_;
};

}  // namespace svp::builder
