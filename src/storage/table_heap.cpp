#include "table_heap.h"

#include <cassert>

TableHeap::TableHeap(BufferPoolManager* bpm, page_id_t first_page_id)
    : bpm_(bpm), first_page_id_(first_page_id), last_page_id_(first_page_id) {
  page_id_t cur = first_page_id;
  while (true) {
    Page* p = bpm_->FetchPage(cur);
    assert(p != nullptr);
    SlottedPage(p->GetData(), false);
    PageHeader* hdr = reinterpret_cast<PageHeader*>(p->GetData());
    page_id_t next = hdr->next_page_id;
    bpm_->UnpinPage(cur, false);
    if (next == INVALID_PAGE_ID) {
      last_page_id_ = cur;
      break;
    }
    cur = next;
  }
}
TableHeap* TableHeap::Create(BufferPoolManager* bpm) {
  page_id_t pid;
  Page* p = bpm->NewPage(&pid);
  assert(p != nullptr);
  SlottedPage(p->GetData(), true);
  PageHeader* hdr = reinterpret_cast<PageHeader*>(p->GetData());
  hdr->next_page_id = INVALID_PAGE_ID;
  bpm->UnpinPage(pid, true);
  return new TableHeap(bpm, pid);
}
page_id_t TableHeap::AppendPage() {
  page_id_t new_pid;
  Page* new_p = bpm_->NewPage(&new_pid);
  assert(new_p != nullptr);
  SlottedPage(new_p->GetData(), true);
  PageHeader* hdr = reinterpret_cast<PageHeader*>(new_p->GetData());
  hdr->next_page_id = INVALID_PAGE_ID;
  bpm_->UnpinPage(new_pid, true);
  Page* last_p = bpm_->FetchPage(last_page_id_);
  PageHeader* last_hdr = reinterpret_cast<PageHeader*>(last_p->GetData());
  last_hdr->next_page_id = new_pid;
  bpm_->UnpinPage(last_page_id_, true);
  last_page_id_ = new_pid;
  return new_pid;
}
bool TableHeap::InsertTuple(const char* data, uint16_t len, RID* rid) {
  page_id_t cur = last_page_id_;
  while (true) {
    Page* p = bpm_->FetchPage(cur);
    if (!p) return false;
    SlottedPage sp(p->GetData(), false);
    if (sp.InsertTuple(data, len, rid)) {
      rid->page_id = cur;
      bpm_->UnpinPage(cur, true);
      return true;
    }
    bpm_->UnpinPage(cur, false);
    cur = AppendPage();
  }
}
bool TableHeap::GetTuple(const RID& rid, char* out_data, uint16_t* out_len) {
  Page* p = bpm_->FetchPage(rid.page_id);
  if (!p) return false;
  SlottedPage sp(p->GetData(), false);
  *out_len = sp.GetTuple(rid.slot_id, out_data);
  bpm_->UnpinPage(rid.page_id, false);
  return *out_len > 0;
}
bool TableHeap::DeleteTuple(const RID& rid) {
  Page* p = bpm_->FetchPage(rid.page_id);
  if (!p) return false;
  SlottedPage sp(p->GetData(), false);
  bool ok = sp.DeleteTuple(rid.slot_id);
  bpm_->UnpinPage(rid.page_id, ok);
  return ok;
}
bool TableHeap::CompactPage(page_id_t page_id) {
  Page* p = bpm_->FetchPage(page_id);
  if (!p) return false;
  SlottedPage sp(p->GetData(), false);
  sp.CompactPage();
  bpm_->UnpinPage(page_id, true);
  return true;
}
TableHeap::Iterator::Iterator(BufferPoolManager* bpm, page_id_t start)
    : bpm_(bpm), cur_page_id_(start), cur_slot_(0) {}
bool TableHeap::Iterator::Next(char* out_data, uint16_t* out_len,
                               RID* out_rid) {
  while (cur_page_id_ != INVALID_PAGE_ID) {
    Page* p = bpm_->FetchPage(cur_page_id_);
    if (!p) return false;
    SlottedPage sp(p->GetData(), false);
    PageHeader* hdr = reinterpret_cast<PageHeader*>(p->GetData());
    int num_slots = hdr->num_slots;
    page_id_t next = hdr->next_page_id;
    while (cur_slot_ < num_slots) {
      int slot = cur_slot_++;
      if (sp.IsSlotDeleted(slot)) continue;
      uint16_t len = sp.GetTuple(slot, out_data);
      *out_len = len;
      out_rid->page_id = cur_page_id_;
      out_rid->slot_id = slot;
      bpm_->UnpinPage(cur_page_id_, false);
      return true;
    }
    bpm_->UnpinPage(cur_page_id_, false);
    cur_page_id_ = next;
    cur_slot_ = 0;
  }
  return false;
}