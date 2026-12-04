#pragma once
#include <list>
#include <unordered_map>
#include <vector>

#include "disk_manager.h"
#include "page.h"

using frame_id_t = int;

class BufferPoolManager {
 public:
  BufferPoolManager(int pool_size, DiskManager* disk_manager);
  ~BufferPoolManager();
  Page* FetchPage(page_id_t page_id);
  Page* NewPage(page_id_t* page_id_out);
  bool UnpinPage(page_id_t page_id, bool is_dirty);
  bool FlushPage(page_id_t page_id);
  bool DeletePage(page_id_t page_id);

 private:
  int pool_size_;
  DiskManager* disk_;
  Page* pages_;
  std::unordered_map<page_id_t, frame_id_t> page_table_;
  std::list<frame_id_t> lru_list_;
  std::unordered_map<frame_id_t, std::list<frame_id_t>::iterator> lru_pos_;
  std::list<frame_id_t> free_list_;
  frame_id_t GetVictimFrame();
  void LRURemove(frame_id_t fid);
  void LRUInsert(frame_id_t fid);
};