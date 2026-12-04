#include "disk_manager.h"

#include <sys/stat.h>

#include <cassert>
#include <cstring>
#include <stdexcept>

DiskManager::DiskManager(const std::string& db_file) : file_name_(db_file) {
  struct stat st;
  bool exists = (stat(db_file.c_str(), &st) == 0);
  if (!exists) {
    std::fstream create(db_file, std::ios::out | std::ios::binary);
    create.close();
    num_pages_ = 0;
  } else {
    num_pages_ = static_cast<int>(st.st_size / PAGE_SIZE);
  }
  db_file_.open(db_file, std::ios::in | std::ios::out | std::ios::binary);
  if (!db_file_.is_open()) {
    throw std::runtime_error("Cannot open database file: " + db_file);
  }
}
DiskManager::~DiskManager() {
  if (db_file_.is_open()) {
    db_file_.flush();
    db_file_.close();
  }
}
int64_t DiskManager::PageOffset(page_id_t page_id) const {
  return static_cast<int64_t>(page_id) * PAGE_SIZE;
}
void DiskManager::ValidatePageId(page_id_t page_id) const {
  if (page_id < 0 || page_id >= num_pages_) {
    throw std::out_of_range("Invalid page_id: " + std::to_string((page_id)));
  }
}
page_id_t DiskManager::AllocatePage() {
  page_id_t new_id = num_pages_;
  db_file_.seekp(PageOffset(new_id), std::ios::beg);
  char zeros[PAGE_SIZE];
  memset(zeros, 0, PAGE_SIZE);
  db_file_.write(zeros, PAGE_SIZE);
  db_file_.flush();
  num_pages_++;
  return new_id;
}
void DiskManager::ReadPage(page_id_t page_id, char* page_data) {
  ValidatePageId(page_id);
  db_file_.seekg(PageOffset(page_id), std::ios::beg);
  db_file_.read(page_data, PAGE_SIZE);
  int bytes_read = db_file_.gcount();
  if (bytes_read < PAGE_SIZE) {
    memset(page_data + bytes_read, 0, PAGE_SIZE - bytes_read);
  }
}
void DiskManager::WritePage(page_id_t page_id, char* page_data) {
  ValidatePageId(page_id);
  db_file_.seekp(PageOffset(page_id), std::ios::beg);
  db_file_.write(page_data, PAGE_SIZE);
  db_file_.flush();
}
