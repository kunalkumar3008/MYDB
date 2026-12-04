#include "btree_page.h"

#include <cassert>
#include <cstring>

BTreeLeafPage::BTreeLeafPage(char* raw, bool is_new, int max_size) : raw_(raw) {
  header_ = reinterpret_cast<BTreePageHeader*>(raw_);
  if (is_new) {
    header_->node_type = BTreeNodeType::LEAF;
    header_->size = 0;
    header_->max_size = max_size;
    header_->parent_id = INVALID_PAGE_ID;
    header_->next_leaf_id = INVALID_PAGE_ID;
  }
}

int32_t BTreeLeafPage::KeyAt(int i) const {
  assert(i >= 0 && i < header_->size);
  return Pairs()[i].key;
}

RID BTreeLeafPage::ValueAt(int i) const {
  assert(i >= 0 && i < header_->size);
  return Pairs()[i].value;
}

void BTreeLeafPage::SetKeyAt(int i, int32_t key) {
  // Insert may temporarily use one extra slot before the split runs.
  assert(i >= 0 && i <= header_->max_size);
  Pairs()[i].key = key;
}
void BTreeLeafPage::SetValueAt(int i, const RID& value) {
  // Keep the same temporary overflow slot used by SetKeyAt.
  assert(i >= 0 && i <= header_->max_size);
  Pairs()[i].value = value;
}

BtreeInternalPage::BtreeInternalPage(char* raw, bool is_new, int max_size)
    : raw_(raw) {
  header_ = reinterpret_cast<BTreePageHeader*>(raw_);
  if (is_new) {
    header_->node_type = BTreeNodeType::INTERNAL;
    header_->size = 0;
    header_->max_size = max_size;
    header_->parent_id = INVALID_PAGE_ID;
    header_->next_leaf_id = INVALID_PAGE_ID;
  }
}

int32_t BtreeInternalPage::KeyAt(int i) const {
  assert(i >= 1 && i <= header_->size);
  return Entries()[i].key;
}
void BtreeInternalPage::SetKeyAt(int i, int key) {
  // Internal-node splits also need one temporary overflow slot.
  assert(i >= 1 && i <= header_->max_size + 1);
  Entries()[i].key = key;
}
page_id_t BtreeInternalPage::ChildAt(int i) const {
  assert(i >= 0 && i <= header_->size);
  if (i == 0) {
    page_id_t child;
    std::memcpy(&child, FirstChildBytes(), sizeof(child));
    return child;
  }
  return Entries()[i - 1].child;
}

void BtreeInternalPage::SetChildAt(int i, page_id_t pid) {
  // Internal-node splits also need one temporary overflow slot.
  assert(i >= 0 && i <= header_->max_size + 1);
  if (i == 0) {
    std::memcpy(FirstChildBytes(), &pid, sizeof(pid));
    return;
  }
  Entries()[i - 1].child = pid;
}

int BtreeInternalPage::LookupChildIndex(int32_t key) const {
  int i = 1;
  while (i <= header_->size && key >= KeyAt(i)) {
    i++;
  }
  return i - 1;
}