#include "parser/lexer.h"
#include "parser/parser.h"
#include "catalog/catalog.h"
#include "index/btree.h"
#include <cstdio>
#include <vector>
#include <cassert>
#include <cmath>
#include <cstring>
#include <iostream>

int main() {
    {
        Lexer lexer("select ID, 'it''s ok', 12.5 from T;");
        auto tokens = lexer.Tokenize();
        assert(tokens[0].type == TokenType::SELECT);
        assert(tokens[1].type == TokenType::IDENTIFIER && tokens[1].value == "ID");
        assert(tokens[3].type == TokenType::STRING && tokens[3].value == "it's ok");
        assert(tokens[4].type == TokenType::COMMA);
        assert(tokens[5].type == TokenType::FLOAT_LIT);
        assert(tokens.back().type == TokenType::END_OF_INPUT);
    }
    {
        auto parse = [](const std::string& sql) {
            Lexer lexer(sql);
            Parser parser(lexer.Tokenize());
            return parser.Parse();
        };
        {
            auto node = parse("CREATE TABLE users (id INT, score FLOAT, name VARCHAR(40));");
            auto* stmt = dynamic_cast<CreateTableStmt*>(node.get());
            assert(stmt && stmt->table == "users" && stmt->columns.size() == 3);
            assert(stmt->columns[0].type == TypeId::INT);
            assert(stmt->columns[1].type == TypeId::FLOAT);
            assert(stmt->columns[2].type == TypeId::VARCHAR && stmt->columns[2].max_len == 40);
        }
        {
            auto node = parse("INSERT INTO users VALUES (7, 2.5, 'Ada');");
            auto* stmt = dynamic_cast<InsertStmt*>(node.get());
            assert(stmt && stmt->table == "users" && stmt->values.size() == 3);
        }
        {
            auto node = parse("SELECT id, name FROM users WHERE score >= 9.5 AND id != 0;");
            auto* stmt = dynamic_cast<SelectStmt*>(node.get());
            assert(stmt && stmt->columns.size() == 2 && stmt->table == "users");
            auto* logical = dynamic_cast<BinaryExpr*>(stmt->where_clause.get());
            assert(logical && logical->op == "AND");
            auto* comparison = dynamic_cast<BinaryExpr*>(logical->left.get());
            assert(comparison && comparison->op == ">=");
        }
        {
            auto node = parse("UPDATE users SET score = score + 1 WHERE id = 7;");
            auto* stmt = dynamic_cast<UpdateStmt*>(node.get());
            assert(stmt && stmt->assignments.size() == 1 && stmt->where_clause);
        }
        {
            auto node = parse("DELETE FROM users WHERE id = 7");
            auto* stmt = dynamic_cast<DeleteStmt*>(node.get());
            assert(stmt && stmt->table == "users" && stmt->where_clause);
        }
        bool rejected = false;
        try { (void)parse("SELECT FROM users;"); } catch (const ParseError&) { rejected = true; }
        assert(rejected);
    }
    {
        Catalog catalog(nullptr);
        Schema schema{"t", {{"i", TypeId::INT, 0}, {"f", TypeId::FLOAT, 0}, {"s", TypeId::VARCHAR, 20}}};
        Tuple tuple{int32_t(42), float(3.25), std::string("hello")};
        char buffer[128]{};
        int bytes = catalog.SerializeTuple(tuple, schema, buffer);
        assert(bytes == 4 + 4 + 4 + 5);
        Tuple decoded = catalog.DeserializeTuple(buffer, schema);
        assert(std::get<int32_t>(decoded[0]) == 42);
        assert(std::fabs(std::get<float>(decoded[1]) - 3.25f) < 1e-6f);
        assert(std::get<std::string>(decoded[2]) == "hello");
    }
    {
        const char* db_path = "build/btree_test.db";
        std::remove(db_path);
        DiskManager disk(db_path);
        BufferPoolManager bpm(64, &disk);
        BPlustree tree(&bpm, 4, 4);

        for (int i = 0; i < 200; ++i) {
            RID rid{i, static_cast<uint16_t>(i)};
            assert(tree.Insert(i, rid));
        }
        for (int i = 0; i < 200; ++i) {
            RID rid{};
            assert(tree.GetValue(i, &rid));
            assert(rid.page_id == i && rid.slot_id == i);
        }

        std::vector<int> range;
        tree.RangeScan(30, 79, [&](int key, const RID&) { range.push_back(key); });
        assert(range.size() == 50);
        for (int i = 0; i < 50; ++i) assert(range[i] == i + 30);

        for (int i = 0; i < 200; i += 2) assert(tree.Delete(i));
        for (int i = 0; i < 200; ++i) {
            RID rid{};
            assert(tree.GetValue(i, &rid) == (i % 2 == 1));
        }
        for (int i = 1; i < 200; i += 2) assert(tree.Delete(i));
        assert(tree.IsEmpty());
    }
    std::cout << "all tests passed\n";
}
