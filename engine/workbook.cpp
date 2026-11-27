#include "workbook.hpp"
#include "miniz.h"
#include "pugixml.hpp"
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <limits>

namespace br {
namespace {
std::string_view local(std::string_view name) {
    auto pos=name.find(':');
    return pos==name.npos ? name : name.substr(pos+1);
}
pugi::xml_node child(pugi::xml_node node,std::string_view name) {
    for (auto entry : node.children()) if (local(entry.name())==name) return entry;
    return {};
}
std::string attr(pugi::xml_node node,std::string_view name) {
    for (auto a : node.attributes()) if (local(a.name())==name) return a.value();
    return {};
}
int integerValue(std::string_view field) {
    int v{};
    auto [last,error]=std::from_chars(field.data(),field.data()+field.size(),v);
    require(error==std::errc{} && last==field.data()+field.size(),"Invalid workbook integer: "+std::string(field));
    return v;
}
std::string textRuns(pugi::xml_node entry) {
    std::string value;
    for (auto part : entry.children()) {
        if (local(part.name())=="t") value+=part.child_value();
        if (local(part.name())=="r") value+=child(part,"t").child_value();
    }
    return value;
}
}

const std::string& DataRow::text(const std::string& column) const {
    auto it=find(column);
    if (it==end()) throw std::runtime_error("Missing workbook column "+column);
    return it->second;
}
double DataRow::number(const std::string& column) const {
    const auto& field=text(column);
    char* end{};
    double value=std::strtod(field.c_str(),&end);
    require(end!=field.data() && end==field.data()+field.size() && std::isfinite(value),
            "Invalid numeric value in "+column);
    return value;
}
int DataRow::integer(const std::string& column) const { return integerValue(text(column)); }

struct Workbook::Impl {
    File file;
    mz_zip_archive zip{};
    std::unordered_map<std::string,std::string> sheets;
    std::vector<std::string> strings;
    explicit Impl(File input):file(std::move(input)) {
        require(bool(file) && mz_zip_reader_init_cfile(&zip,file.get(),0,0),"Cannot open Battle Realms.xlsx");
    }
    ~Impl() { mz_zip_reader_end(&zip); }

    pugi::xml_document part(const std::string& name) {
        int idx=mz_zip_reader_locate_file(&zip,name.c_str(),nullptr,MZ_ZIP_FLAG_CASE_SENSITIVE);
        mz_zip_archive_file_stat stat{};
        require(idx>=0 && mz_zip_reader_file_stat(&zip,idx,&stat) && stat.m_uncomp_size<=32*1024*1024,
                "Missing or oversized OOXML part: "+name);
        Bytes data(size_t(stat.m_uncomp_size));
        require(mz_zip_reader_extract_to_mem(&zip,idx,data.data(),data.size(),0),"Invalid OOXML part: "+name);
        pugi::xml_document doc;
        require(bool(doc.load_buffer(data.data(),data.size())),"Invalid workbook XML in "+name);
        return doc;
    }
};

Workbook::Workbook(File source):impl_(std::make_unique<Impl>(std::move(source))) {
    auto relationships=impl_->part("xl/_rels/workbook.xml.rels");
    std::unordered_map<std::string,std::string> parts;
    for (auto node : relationships.document_element().children()) {
        if (attr(node,"TargetMode")=="External") continue;
        auto target=attr(node,"Target");
        require(!target.empty(),"Empty workbook relationship target");
        std::string part=target.front()=='/' ? target.substr(1) : "xl/"+target;
        parts.emplace(attr(node,"Id"),part);
        if (!attr(node,"Type").ends_with("/sharedStrings")) continue;
        auto shared=impl_->part(part);
        for (auto entry : shared.document_element().children())
            if (local(entry.name())=="si") impl_->strings.push_back(textRuns(entry));
    }
    auto book=impl_->part("xl/workbook.xml");
    for (auto sheet : child(book.document_element(),"sheets").children()) {
        auto it=parts.find(attr(sheet,"id"));
        require(it!=parts.end(),"Unresolved worksheet relationship");
        impl_->sheets.emplace(attr(sheet,"name"),it->second);
    }
}
Workbook::~Workbook()=default;

std::vector<DataRow> Workbook::rows(const std::string& sheet) const {
    auto path=impl_->sheets.find(sheet);
    require(path!=impl_->sheets.end(),"No worksheet named "+sheet);
    auto data=impl_->part(path->second);
    std::vector<DataRow> records;
    DataRow headings;
    for (auto row : child(data.document_element(),"sheetData").children()) {
        DataRow result;
        for (auto cell : row.children()) {
            if (local(cell.name())!="c") continue;
            auto type=attr(cell,"t"), col=attr(cell,"r");
            auto digits=col.find_first_of("0123456789");
            require(digits>0 && digits!=col.npos,"Missing workbook cell address");
            col.resize(digits);
            auto v=child(cell,"v");
            if (!v && type!="inlineStr") {
                require(!child(cell,"f"),"Formula has no cached value");
                continue;
            }
            std::string value=type=="inlineStr" ? textRuns(child(cell,"is")) : v.child_value();
            if (type=="s") {
                int idx=integerValue(value);
                require(idx>=0 && size_t(idx)<impl_->strings.size(),"Invalid shared string index");
                value=impl_->strings[idx];
            }
            result.emplace(headings.empty() ? col : headings.text(col),std::move(value));
        }
        if (result.empty()) continue;
        if (headings.empty()) headings=std::move(result);
        else records.push_back(std::move(result));
    }
    return records;
}
}
