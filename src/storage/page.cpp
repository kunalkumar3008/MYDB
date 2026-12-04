#include "page.h"

#include <cassert>
#include <cstring>

SlottedPage::SlottedPage(char* raw_data, bool is_new) : raw_(raw_data) {
  header_ = reinterpret_cast<PageHeader*>(raw_);
  if (is_new) {
    header_->num_slots = 0;
    header_->free_space_ptr = sizeof(PageHeader);
    header_->tuple_end_ptr = PAGE_SIZE;
  }
}

SlotEntry* SlottedPage::GetSlot(uint16_t slot_id) const {
  char* slot_region = raw_ + sizeof(PageHeader);
  return reinterpret_cast<SlotEntry*>(slot_region) + slot_id;
}

int SlottedPage::GetFreeSpace() const {
  return header_->tuple_end_ptr - header_->free_space_ptr -
         static_cast<int>(sizeof(SlotEntry));
}

bool SlottedPage::IsSlotDeleted(uint16_t slot_id) const {
  return GetSlot(slot_id)->length == 0;
}

bool SlottedPage::InsertTuple(const char* tuple_data, uint16_t tuple_len,
                              RID* rid) {
  const int needed =
      static_cast<int>(tuple_len) + static_cast<int>(sizeof(SlotEntry));
  if (GetFreeSpace() < needed) return false;

  header_->tuple_end_ptr -= tuple_len;
  std::memcpy(raw_ + header_->tuple_end_ptr, tuple_data, tuple_len);

  const uint16_t slot_id = static_cast<uint16_t>(header_->num_slots);
  SlotEntry* slot = GetSlot(slot_id);
  slot->offset = static_cast<uint16_t>(header_->tuple_end_ptr);
  slot->length = tuple_len;

  header_->num_slots++;
  header_->free_space_ptr += sizeof(SlotEntry);
  rid->slot_id = slot_id;
  return true;
}

uint16_t SlottedPage::GetTuple(uint16_t slot_id, char* out_data) const {
  if (slot_id >= static_cast<uint16_t>(header_->num_slots)) return 0;

  SlotEntry* slot = GetSlot(slot_id);
  if (slot->length == 0) return 0;

  std::memcpy(out_data, raw_ + slot->offset, slot->length);
  return slot->length;
}

bool SlottedPage::DeleteTuple(uint16_t slot_id) {
  if (slot_id >= static_cast<uint16_t>(header_->num_slots)) return false;

  SlotEntry* slot = GetSlot(slot_id);
  if (slot->length == 0) return false;

  slot->length = 0;
  return true;
}

void SlottedPage::CompactPage() {
  char scratch[PAGE_SIZE];
  int write_ptr = PAGE_SIZE;
  const int num_slots = header_->num_slots;

  // Pack live tuples from the end of the page, keeping their slot IDs
  // unchanged.
  for (int slot_id = 0; slot_id < num_slots; slot_id++) {
    SlotEntry* slot = GetSlot(slot_id);
    if (slot->length == 0) continue;

    write_ptr -= slot->length;
    std::memcpy(scratch + write_ptr, raw_ + slot->offset, slot->length);
    slot->offset = static_cast<uint16_t>(write_ptr);
  }

  const int packed_len = PAGE_SIZE - write_ptr;
  if (packed_len > 0) {
    std::memcpy(raw_ + write_ptr, scratch + write_ptr, packed_len);
  }
  header_->tuple_end_ptr = write_ptr;
}
