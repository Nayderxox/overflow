#include <sqlite3.h>

#include <cassert>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

static bool exec_sql(sqlite3* db, const char* sql) {
    char* err = nullptr;
    const int rc = sqlite3_exec(db, sql, nullptr, nullptr, &err);
    if (rc != SQLITE_OK) {
        std::cerr << "SQLite error: " << (err ? err : "unknown") << "\n";
        sqlite3_free(err);
        return false;
    }
    return true;
}

int main() {
    sqlite3* db = nullptr;
    if (sqlite3_open(":memory:", &db) != SQLITE_OK) {
        std::cerr << "Failed to open in-memory SQLite DB\n";
        return 1;
    }

    if (!exec_sql(db, "PRAGMA foreign_keys = ON;")) {
        sqlite3_close(db);
        return 1;
    }

    const char* create_sql =
        "CREATE TABLE smoke_test (id INTEGER PRIMARY KEY, label TEXT NOT NULL);"
        "INSERT INTO smoke_test (label) VALUES ('overflow_ok');";
    if (!exec_sql(db, create_sql)) {
        sqlite3_close(db);
        return 1;
    }

    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT COUNT(*) FROM smoke_test;", -1, &stmt, nullptr) != SQLITE_OK) {
        std::cerr << "Failed to prepare statement\n";
        sqlite3_close(db);
        return 1;
    }

    int count = 0;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        count = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);
    sqlite3_close(db);

    if (count != 1) {
        std::cerr << "Expected count=1, got " << count << "\n";
        return 1;
    }

    std::cout << "SQLite3 smoke test PASSED (version " << sqlite3_libversion() << ")\n";
    return 0;
}
