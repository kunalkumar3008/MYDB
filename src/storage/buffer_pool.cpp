#include "buffer_pool.h"

#include <cstring>
#include <stdexcept>
BufferPoolManager::BufferPoolManager(int pool_size, DiskManager* disk)
    : pool_size_(pool_size), disk_(disk) {
  pages_ = new Page[pool_size];
  for (int i = 0; i < pool_size; i++) {
    free_list_.push_back(i);
  }
}
BufferPoolManager::~BufferPoolManager() {
  for (int i = 0; i < pool_size_; i++) {
    if (pages_[i].is_dirty_ && pages_[i].page_id_ != INVALID_PAGE_ID) {
      disk_->WritePage(pages_[i].page_id_, pages_[i].data_);
    }
  }
  delete[] pages_;
}

void BufferPoolManager::LRUInsert(frame_id_t fid) {
  lru_list_.push_front(fid);
  lru_pos_[fid] = lru_list_.begin();
}
void BufferPoolManager::LRURemove(frame_id_t fid) {
  auto it = lru_pos_.find(fid);
  if (it != lru_pos_.end()) {
    lru_list_.erase(it->second);
    lru_pos_.erase(it);
  }
}
frame_id_t BufferPoolManager::GetVictimFrame() {
  if (!free_list_.empty()) {
    frame_id_t fid = free_list_.front();
    free_list_.pop_front();
    return fid;
  }
  if (lru_list_.empty()) {
    return -1;
  }
  frame_id_t victim = lru_list_.back();
  LRURemove(victim);
  Page& page = pages_[victim];
  if (page.is_dirty_) {
    disk_->WritePage(page.page_id_, page.data_);
    page.is_dirty_ = false;
  }
  page_table_.erase(page.page_id_);
  page.page_id_ = INVALID_PAGE_ID;
  return victim;
}
Page* BufferPoolManager::FetchPage(page_id_t page_id) {
  auto it = page_table_.find(page_id);
  if (it != page_table_.end()) {
    frame_id_t fid = it->second;
    pages_[fid].pin_count_++;
    LRURemove(fid);
    return &pages_[fid];
  }
  frame_id_t fid = GetVictimFrame();
  if (fid == -1) return nullptr;
  Page& page = pages_[fid];
  disk_->ReadPage(page_id, page.data_);
  page.page_id_ = page_id;
  page.pin_count_ = 1;
  page.is_dirty_ = false;
  page_table_[page_id] = fid;
  return &page;
}
Page* BufferPoolManager::NewPage(page_id_t* page_id_out) {
  frame_id_t fid = GetVictimFrame();
  if (fid == -1) return nullptr;
  page_id_t new_id = disk_->AllocatePage();
  Page& page = pages_[fid];
  memset(page.data_, 0, PAGE_SIZE);
  page.page_id_ = new_id;
  page.pin_count_ = 1;
  page.is_dirty_ = false;
  page_table_[new_id] = fid;
  *page_id_out = new_id;
  return &page;
}
bool BufferPoolManager::UnpinPage(page_id_t page_id, bool is_dirty) {
  auto it = page_table_.find(page_id);
  if (it == page_table_.end()) return false;
  frame_id_t fid = it->second;
  Page& page = pages_[fid];
  if (page.pin_count_ <= 0) return false;
  page.pin_count_--;
  if (is_dirty) page.is_dirty_ = true;
  if (page.pin_count_ == 0) {
    LRUInsert(fid);
  }
  return true;
}
bool BufferPoolManager::FlushPage(page_id_t page_id) {
  auto it = page_table_.find(page_id);
  if (it == page_table_.end()) return false;
  Page& page = pages_[it->second];
  disk_->WritePage(page_id, page.data_);
  page.is_dirty_ = false;
  return true;
}
bool BufferPoolManager::DeletePage(page_id_t page_id) {
  auto it = page_table_.find(page_id);
  if (it == page_table_.end()) {
    return true;
  }
  frame_id_t fid = it->second;
  Page& page = pages_[fid];
  if (page.pin_count_ > 0) {
    return false;
  }
  LRURemove(fid);
  page_table_.erase(page_id);
  page.page_id_ = INVALID_PAGE_ID;
  page.is_dirty_ = false;
  free_list_.push_back(fid);
  return true;
}