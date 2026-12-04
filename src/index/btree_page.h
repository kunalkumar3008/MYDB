#pragma once
#include <cstdint>
#include <cstring>

#include "../storage/disk_manager.h"
#include "../storage/page.h"

enum class BTreeNodeType : uint8_t { INTERNAL = 1, LEAF = 2 };
#pragma pack(push, 1)
struct BTreePageHeader {
  BTreeNodeType node_type;
  int32_t size;
  int32_t max_size;
  page_id_t parent_id;
  page_id_t next_leaf_id;
};
#pragma pack(pop)
static_assert(sizeof(BTreePageHeader) == 17,
              "BTreePageHeader must be 17 bytes");

class BTreeLeafPage {
 public:
  explicit BTreeLeafPage(char* raw, bool is_new, int max_size);
  bool IsLeaf() const { return header_->node_type == BTreeNodeType::LEAF; }
  int GetSize() const { return header_->size; }
  int GetMaxSize() const { return header_->max_size; }
  page_id_t GetParentid() const { return header_->parent_id; }
  page_id_t GetNextLeafId() const { return header_->next_leaf_id; }

  void SetParentId(page_id_t pid) { header_->parent_id = pid; }
  void SetNextLeafId(page_id_t pid) { header_->next_leaf_id = pid; }

  int32_t KeyAt(int i) const;
  RID ValueAt(int i) const;
  void SetKeyAt(int i, int32_t key);
  void SetValueAt(int i, const RID& val);
  static int MaxPairsPerPage() {
    return (PAGE_SIZE - (int)sizeof(BTreePageHeader)) / (int)sizeof(LeafPair);
  }

 private:
#pragma pack(push, 1)
  struct LeafPair {
    int32_t key;
    RID value;
  };
#pragma pack(pop)
  char* raw_;
  BTreePageHeader* header_;

  LeafPair* Pairs() const {
    return reinterpret_cast<LeafPair*>(raw_ + sizeof(BTreePageHeader));
  }
};

class BtreeInternalPage {
 public:
  explicit BtreeInternalPage(char* raw, bool is_new, int max_size);
  bool IsLeaf() const { return false; }
  int GetSize() const { return header_->size; }
  int GetMaxSize() const { return header_->max_size; }
  page_id_t GetParentid() const { return header_->parent_id; }

  void SetParentId(page_id_t pid) { header_->parent_id = pid; }

  int32_t KeyAt(int i) const;
  void SetKeyAt(int i, int32_t key);

  page_id_t ChildAt(int i) const;
  void SetChildAt(int i, page_id_t pid);

  int LookupChildIndex(int32_t key) const;

  static int MaxKeysPerPage() {
    return (PAGE_SIZE - (int)sizeof(BTreePageHeader) - (int)sizeof(page_id_t)) /
           (int)sizeof(InternalEntry);
  }

 private:
#pragma pack(push, 1)
  struct InternalEntry {
    int32_t key;
    page_id_t child;
  };
#pragma pack(pop)

  char* raw_;
  BTreePageHeader* header_;

  char* FirstChildBytes() const { return raw_ + sizeof(BTreePageHeader); }
  InternalEntry* Entries() const {
    return reinterpret_cast<InternalEntry*>(raw_ + sizeof(BTreePageHeader) +
                                            sizeof(page_id_t));
  }
};