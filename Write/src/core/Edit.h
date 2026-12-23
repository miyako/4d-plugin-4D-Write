// Changes to a document. Each validates nothing: callers have done that. Positions are those of the story before the change.
#pragma once
#include "Model.h"

namespace wr {

// Boundaries of characters as people see them, and of words. ICU supplies them (typography/); the default knows
// surrogates, combining marks, joiners and flags, and words as runs of letters.
class TextBreaks {
public:
    virtual ~TextBreaks() = default;
    virtual std::vector<std::int32_t> graphemes(const std::u16string&);          // sorted, with 0 and the length
    virtual std::vector<std::int32_t> words(const std::u16string&, const std::string& language);
};
void setTextBreaks(TextBreaks*);
TextBreaks& textBreaks();
bool wordCharacter(char32_t);
std::int32_t clusterStart(const std::u16string&, std::int32_t);
std::int32_t clusterEnd(const std::u16string&, std::int32_t);
Range snapped(const Flat&, Range);                // TXT-7
std::int32_t nextCluster(const Flat&, std::int32_t position, bool back);

// A piece of a story. The last paragraph is open: it has no mark, and what follows the place joins it.
using Fragment = Blocks;
Fragment fragmentOfText(std::u16string_view, const Run& look, PropsPtr paragraph);   // CR and CRLF end paragraphs, LF breaks a line
Fragment copyRange(const Document&, const StoryRef&, Range);
void renewIds(Blocks&);

void eraseRange(Document&, const StoryRef&, Range);
std::int32_t insertFragment(Document&, const StoryRef&, std::int32_t at, Fragment);  // the position after it
std::int32_t insertObject(Document&, const StoryRef&, std::int32_t at, Object, const Run* look = nullptr);
void replaceObject(Document&, const StoryRef&, std::int32_t at, ObjectPtr);          // null: removes it
void formatCharacters(Document&, const StoryRef&, Range, const std::function<void(Run&)>&);          // an empty range in an empty paragraph changes what is typed there
void formatParagraphs(Document&, const StoryRef&, Range, const std::function<void(Paragraph&)>&);    // all that the range touches
void updateParagraph(Document&, const StoryRef&, const Path&, ParagraphPtr);
void insertSection(Document&, std::int32_t at, std::int32_t kind);                   // in the body
Props effective(const Document&, const Paragraph&, const Run*);                      // defaults, paragraph, characters
std::int32_t sectionAt(const Document&, const StoryRef&, std::int32_t position);
Section& mutableSection(Document&, std::int32_t);                                    // until the next copy of the document

// ---- tables -------------------------------------------------------------------------------------------------------------
struct CellRef { Path table; std::int32_t row = 0, column = 0; };                    // table: the path to its block
std::optional<CellRef> cellAt(const Document&, const StoryRef&, std::int32_t position);
const Table* tableAt(const Document&, const StoryRef&, const Path&);
void updateTable(Document&, const StoryRef&, const Path&, const std::function<void(Table&)>&);
Table makeTable(std::int32_t rows, std::int32_t columns, double width, PropsPtr characters);
void insertTable(Document&, const StoryRef&, std::int32_t at, Table);
void insertRows(Table&, std::int32_t before, std::int32_t count);
void deleteRows(Table&, std::int32_t first, std::int32_t count);
void insertColumns(Table&, std::int32_t before, std::int32_t count);
void deleteColumns(Table&, std::int32_t first, std::int32_t count);
bool mergeCells(Table&, std::int32_t top, std::int32_t left, std::int32_t bottom, std::int32_t right);
bool splitCell(Table&, std::int32_t row, std::int32_t column);
void removeTable(Document&, const StoryRef&, const Path&);
bool tabbedToTable(Document&, const StoryRef&, Range, double width);                 // TBL-3
void tidy(Table&);                                                                  // every row has a cell for every column

}  // namespace wr
