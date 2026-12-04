#pragma once
#include <functional>

#include "../storage/buffer_pool.h"
#include "btree_page.h"

class BPlustree {
 public:
  BPlustree(BufferPoolManager* bpm, int max_leaf_size, int max_internal_size);
  bool Insert(int32_t key, const RID& value);
  bool GetValue(int32_t key, RID* result);
  bool Delete(int32_t key);
  void RangeScan(int32_t low, int32_t high,
                 std::function<void(int32_t, const RID&)> cb);

  bool IsEmpty() const { return root_page_id_ == INVALID_PAGE_ID; }
  page_id_t GetRootPageId() const { return root_page_id_; }

 private:
  BufferPoolManager* bpm_;
  page_id_t root_page_id_;
  int max_leaf_size_;
  int max_internal_size_;

  page_id_t FindLeaf(int32_t key);
  void SplitLeaf(page_id_t leaf_pid);
  void SplitInternal(page_id_t internal_pid);
  void PushUpToParent(page_id_t child_pid, int32_t new_key,
                      page_id_t new_child_pid);
  void FixLeafUnderflow(page_id_t leaf_pid);
  void FixInternalUnderflow(page_id_t internal_pid);
};