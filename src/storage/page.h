#pragma once
#include <cstdint>
#include <cstring>

#include "disk_manager.h"
class Page {
 public:
  Page() { memset(data_, 0, PAGE_SIZE); }
  char* GetData() { return data_; }
  page_id_t GetPageId() const { return page_id_; }
  int GetPinCount() const { return pin_count_; }
  bool IsDirty() const { return is_dirty_; }

 private:
  char data_[PAGE_SIZE];
  page_id_t page_id_ = INVALID_PAGE_ID;
  int pin_count_ = 0;
  bool is_dirty_ = false;
  friend class BufferPoolManager;
};

#pragma pack(push, 1)
struct RID {
  page_id_t page_id;
  uint16_t slot_id;
  bool operator==(const RID& o) const {
    return page_id == o.page_id && slot_id == o.slot_id;
  }
};
#pragma pack(pop)
#pragma pack(push, 1)
struct PageHeader {
  int32_t num_slots;
  int32_t free_space_ptr;
  int32_t tuple_end_ptr;
  page_id_t next_page_id;
};
struct SlotEntry {
  uint16_t offset;
  uint16_t length;
};
#pragma pack(pop)

static_assert(sizeof(PageHeader) == 16, "");
static_assert(sizeof(SlotEntry) == 4, "");

class SlottedPage {
 public:
  explicit SlottedPage(char* raw_data, bool is_new);
  bool InsertTuple(const char* tuple_data, uint16_t tuple_en, RID* rid);
  uint16_t GetTuple(uint16_t slot_id, char* out_data) const;
  bool DeleteTuple(uint16_t slot_id);
  int GetNumSlots() const { return header_->num_slots; }
  int GetFreeSpace() const;
  bool IsSlotDeleted(uint16_t slot_id) const;
  void CompactPage();

 private:
  char* raw_;
  PageHeader* header_;
  SlotEntry* GetSlot(u_int16_t slot_id) const;
};