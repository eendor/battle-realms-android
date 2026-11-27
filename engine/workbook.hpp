#pragma once
#include "archive.hpp"

namespace br {
struct DataRow : std::unordered_map<std::string,std::string> {
    const std::string& text(const std::string& column) const;
    double number(const std::string& column) const;
    int integer(const std::string& column) const;
};

// Read OOXML directly from a seekable SAF descriptor or a host FILE.
class Workbook {
public:
    explicit Workbook(File source);
    ~Workbook();
    Workbook(const Workbook&)=delete;
    Workbook& operator=(const Workbook&)=delete;
    std::vector<DataRow> rows(const std::string& sheet) const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
