#pragma once
#include <cstring>
#include <fstream>
using page_id_t = int32_t;
constexpr int PAGE_SIZE = 4096;
constexpr page_id_t INVALID_PAGE_ID = -1;

class DiskManager {
 public:
  explicit DiskManager(const std::string& db_file);
  ~DiskManager();
  page_id_t AllocatePage();
  void ReadPage(page_id_t page_id, char* page_data);
  void WritePage(page_id_t page_id, char* page_data);
  int GetNumPages() const { return num_pages_; }

 private:
  std::fstream db_file_;
  std::string file_name_;
  int num_pages_;
  int64_t PageOffset(page_id_t page_id) const;
  void ValidatePageId(page_id_t page_id) const;
};