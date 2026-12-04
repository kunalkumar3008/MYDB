#include <cassert>
#include <cstdio>
#include "../src/storage/disk_manager.h"
#include "../src/storage/buffer_pool.h"
#include "../src/catalog/catalog.h"
#include "../src/parser/lexer.h"
#include "../src/parser/parser.h"
#include "../src/execution/executor.h"

static QueryResult Run(Executor& ex, const std::string& sql) {
    Lexer lexer(sql);
    Parser parser(lexer.Tokenize());
    auto ast=parser.Parse();
    return ex.Execute(*ast);
}
int main() {
    const char* file="build/executor_test.db";
    std::remove(file);
    DiskManager disk(file);
    BufferPoolManager bpm(32,&disk);
    Catalog catalog(&bpm);
    Executor executor(&catalog);
    assert(Run(executor,"CREATE TABLE students (id INT, marks FLOAT, name VARCHAR(20));").success);
    assert(Run(executor,"INSERT INTO students VALUES (1, 92.5, 'Ada');").success);
    assert(Run(executor,"INSERT INTO students VALUES (2, 85, 'Grace');").success);
    assert(Run(executor,"CREATE UNIQUE INDEX students_id_idx ON students(id);").success);
    auto indexed = Run(executor,"SELECT name FROM students WHERE id = 2;");
    assert(indexed.success && indexed.rows.size()==1);
    assert(indexed.message.find("B+ tree point lookup") != std::string::npos);
    auto range = Run(executor,"SELECT id FROM students WHERE id >= 1;");
    assert(range.success && range.rows.size()==2);
    assert(range.message.find("B+ tree range scan") != std::string::npos);
    auto reversed_range = Run(executor,"SELECT id FROM students WHERE 2 > id;");
    assert(reversed_range.success && reversed_range.rows.size()==1);
    assert(std::get<int32_t>(reversed_range.rows[0][0])==1);
    auto duplicate = Run(executor,"INSERT INTO students VALUES (2, 70, 'Duplicate');");
    assert(!duplicate.success);
    auto selected=Run(executor,"SELECT * FROM students WHERE marks > 90;");
    assert(selected.success && selected.rows.size()==1 && selected.columns.size()==3);
    assert(std::get<int32_t>(selected.rows[0][0])==1);
    assert(std::get<std::string>(selected.rows[0][2])=="Ada");
    auto deleted=Run(executor,"DELETE FROM students WHERE id = 1;");
    assert(deleted.success && deleted.message=="1 rows deleted");
    auto remaining=Run(executor,"SELECT id FROM students;");
    assert(remaining.success && remaining.rows.size()==1);
    assert(std::get<int32_t>(remaining.rows[0][0])==2);
    auto updated=Run(executor,"UPDATE students SET marks = marks + 5, name = 'Grace Hopper' WHERE id = 2;");
    assert(updated.success && updated.message=="1 rows updated");
    auto after_update=Run(executor,"SELECT marks, name FROM students WHERE id = 2;");
    assert(after_update.success && after_update.rows.size()==1);
    assert(std::get<float>(after_update.rows[0][0])==90.0f);
    assert(std::get<std::string>(after_update.rows[0][1])=="Grace Hopper");
    assert(Run(executor,"INSERT INTO students VALUES (1, 77, 'Reused');").success);
    auto conflicting_update = Run(executor,"UPDATE students SET id = 1 WHERE id = 2;");
    assert(!conflicting_update.success);
    // A failed update must leave the old index entry intact.
    auto still_old_key = Run(executor,"SELECT * FROM students WHERE id = 2;");
    assert(still_old_key.success && still_old_key.rows.size()==1);
    auto updated_key = Run(executor,"UPDATE students SET id = 3 WHERE id = 2;");
    assert(updated_key.success);
    auto old_key_lookup = Run(executor,"SELECT * FROM students WHERE id = 2;");
    assert(old_key_lookup.success && old_key_lookup.rows.empty());
    auto new_key_lookup = Run(executor,"SELECT * FROM students WHERE id = 3;");
    assert(new_key_lookup.success && new_key_lookup.rows.size()==1);
    auto deleted_key = Run(executor,"DELETE FROM students WHERE id = 3;");
    assert(deleted_key.success);
    auto after_delete_lookup = Run(executor,"SELECT * FROM students WHERE id = 3;");
    assert(after_delete_lookup.success && after_delete_lookup.rows.empty());

    // Creating a UNIQUE index must fail if duplicate values already exist.
    assert(Run(executor,"CREATE TABLE duplicate_ids (id INT, label VARCHAR(10));").success);
    assert(Run(executor,"INSERT INTO duplicate_ids VALUES (7, 'first');").success);
    assert(Run(executor,"INSERT INTO duplicate_ids VALUES (7, 'second');").success);
    auto bad_index = Run(executor,"CREATE UNIQUE INDEX duplicate_ids_idx ON duplicate_ids(id);");
    assert(!bad_index.success);
    // A failed index build must not leave catalog metadata behind.
    auto no_index = Run(executor,"SELECT * FROM duplicate_ids WHERE id = 7;");
    assert(no_index.success && no_index.rows.size()==2);
    assert(no_index.message.find("table scan") != std::string::npos);

    // Index names must be unique across the catalog.
    assert(Run(executor,"CREATE TABLE other_table (id INT);").success);
    auto duplicate_name = Run(executor,"CREATE UNIQUE INDEX students_id_idx ON other_table(id);");
    assert(!duplicate_name.success);
}
