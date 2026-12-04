#pragma once
#include "buffer_pool.h"
#include "page.h"
class TableHeap {
 public:
  TableHeap(BufferPoolManager* bpm, page_id_t first_page_id);
  static TableHeap* Create(BufferPoolManager* bpm);
  bool InsertTuple(const char* data, uint16_t len, RID* rid);
  bool GetTuple(const RID& rid, char* out_data, uint16_t* out_len);
  bool DeleteTuple(const RID& rid);
  // Repack live tuples on a page after deletes have left gaps.
  bool CompactPage(page_id_t page_id);
  page_id_t GetFirstPageID() const { return first_page_id_; }
  class Iterator {
   public:
    Iterator(BufferPoolManager* bpm, page_id_t start);
    bool Next(char* out_data, uint16_t* out_len, RID* out_rid);

   private:
    BufferPoolManager* bpm_;
    page_id_t cur_page_id_;
    int cur_slot_;
    void AdvanceToNextLive();
  };
  Iterator Begin() { return Iterator(bpm_, first_page_id_); }

 private:
  BufferPoolManager* bpm_;
  page_id_t first_page_id_;
  page_id_t last_page_id_;

  page_id_t AppendPage();
  friend class Catalog;
};