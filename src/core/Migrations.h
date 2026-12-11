// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <SQLiteCpp/SQLiteCpp.h>

namespace moodboost {

class Migrations {
public:
    static constexpr int kLatestVersion = 1;

    static int readUserVersion(SQLite::Database& db);
    static bool apply(SQLite::Database& db, QString* errorOut = nullptr);
};

} // namespace moodboost
