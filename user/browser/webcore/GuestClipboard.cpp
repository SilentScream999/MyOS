// The offline content process has one private clipboard. No host paths,
// desktop selection or user clipboard are accessible to the guest page.
#include "config.h"
#include "Pasteboard.h"
#include "PasteboardContext.h"
#include "PasteboardCustomData.h"
#include "Editor.h"
#include "ColorSerialization.h"
#include "SharedBuffer.h"
#include "Image.h"
#include <wtf/NeverDestroyed.h>

namespace WebCore {
namespace {
struct Clipboard {
    PasteboardCustomData data;
    String imageType;
    bool smart { false };
};
Clipboard& clipboard()
{
    static NeverDestroyed<Clipboard> storage;
    return storage.get();
}
}

Pasteboard::Pasteboard(std::unique_ptr<PasteboardContext>&& context)
    : m_context(WTF::move(context)) { }

std::unique_ptr<Pasteboard> Pasteboard::createForCopyAndPaste(std::unique_ptr<PasteboardContext>&& context)
{
    return makeUnique<Pasteboard>(WTF::move(context));
}

Vector<String> Pasteboard::typesForLegacyUnsafeBindings()
{
    Vector<String> types;
    clipboard().data.forEachType([&](const String& type) { types.append(type); });
    return types;
}

Vector<String> Pasteboard::typesSafeForBindings(const String& origin)
{
    Vector<String> types;
    bool sameOrigin = !origin.isEmpty() && origin == readOrigin();
    clipboard().data.forEachType([&](const String& type) {
        if (sameOrigin || type == "text/plain"_s || type == "text/uri-list"_s)
            types.append(type);
    });
    return types;
}

bool Pasteboard::hasData() { return !typesForLegacyUnsafeBindings().isEmpty(); }
bool Pasteboard::canSmartReplace() { return clipboard().smart; }
String Pasteboard::readOrigin() { return clipboard().data.origin(); }
String Pasteboard::readString(const String& type) { return clipboard().data.readString(type); }
String Pasteboard::readStringInCustomData(const String& type) { return clipboard().data.readStringInCustomData(type); }

void Pasteboard::clear()
{
    auto& state = clipboard();
    state.data.clear();
    state.data.setOrigin(String { });
    state.imageType = { };
    state.smart = false;
}

void Pasteboard::clear(const String& type)
{
    clipboard().data.clear(type);
    if (type == clipboard().imageType)
        clipboard().imageType = { };
    if (type == "text/plain"_s)
        clipboard().smart = false;
}

void Pasteboard::writeString(const String& type, const String& value)
{
    clipboard().data.writeString(type, value);
}

void Pasteboard::writePlainText(const String& text, SmartReplaceOption option)
{
    clear();
    writeString("text/plain"_s, text);
    clipboard().smart = option == CanSmartReplace;
}

void Pasteboard::writeMarkup(const String& markup)
{
    clear();
    writeString("text/html"_s, markup);
}

void Pasteboard::write(const PasteboardURL& value)
{
    writePlainText(value.url.string(), CannotSmartReplace);
    if (value.url.protocolIsInHTTPFamily())
        writeString("text/uri-list"_s, value.url.string());
}

void Pasteboard::writeTrustworthyWebURLsPboardType(const PasteboardURL& value)
{
    if (value.url.protocolIsInHTTPFamily())
        writeString("text/uri-list"_s, value.url.string());
}

void Pasteboard::write(const Color& value) { writePlainText(serializationForHTML(value), CannotSmartReplace); }
void Pasteboard::write(const PasteboardBuffer& item)
{
    clear();
    if (item.data)
        clipboard().data.writeData(item.type, Ref { *item.data });
}

void Pasteboard::write(const PasteboardImage& item)
{
    write(item.url);
    if (item.resourceData && item.resourceMIMEType.startsWith("image/"_s)) {
        clipboard().data.writeData(item.resourceMIMEType, Ref { *item.resourceData });
        clipboard().imageType = item.resourceMIMEType;
    }
}

void Pasteboard::writeCustomData(const Vector<PasteboardCustomData>& items)
{
    clear();
    if (items.isEmpty())
        return;
    auto& data = clipboard().data;
    auto& item = items.first();
    data.setOrigin(item.origin());
    item.forEachPlatformStringOrBuffer([&](auto& type, auto& value) {
        if (auto buffer = std::get_if<Ref<SharedBuffer>>(&value))
            data.writeData(type, buffer->copyRef());
        else
            data.writeString(type, std::get<String>(value));
    });
    item.forEachCustomString([&](auto& type, auto& value) { data.writeStringInCustomData(type, value); });
}

void Pasteboard::read(PasteboardPlainText& text, PlainTextURLReadingPolicy policy, std::optional<size_t> index)
{
    text.text = { };
    if (index.value_or(0))
        return;
    text.text = readString("text/plain"_s);
    if (text.text.isEmpty() && policy == PlainTextURLReadingPolicy::AllowURL)
        text.text = readString("text/uri-list"_s);
}

Pasteboard::FileContentState Pasteboard::fileContentState()
{
    return clipboard().imageType.isEmpty() ? FileContentState::NoFileOrImageData : FileContentState::InMemoryImage;
}

void Pasteboard::read(PasteboardFileReader& reader, std::optional<size_t> index)
{
    auto type = clipboard().imageType;
    if (index.value_or(0) || type.isEmpty() || !reader.shouldReadBuffer(type))
        return;
    if (auto buffer = clipboard().data.readBuffer(type))
        reader.readBuffer({ }, type, buffer.releaseNonNull());
}

// The generic WebCore header has no rich paste payload or content reader
// callbacks. The editor explicitly uses the plain-text route on this port.
void Pasteboard::read(PasteboardWebContentReader& reader, WebContentReadingPolicy, std::optional<size_t> index)
{
    reader.setContentOrigin(index.value_or(0) ? String { } : readOrigin());
}

void Pasteboard::write(const PasteboardWebContent&) { clear(); }
void Editor::pasteWithPasteboard(Pasteboard* board, OptionSet<PasteOption> options)
{
    if (board && options.contains(PasteOption::AllowPlainText))
        pasteAsPlainTextWithPasteboard(*board);
}

void Editor::writeSelectionToPasteboard(Pasteboard& board)
{
    board.writePlainText(selectedTextForDataTransfer(), canSmartCopyOrDelete() ? Pasteboard::CanSmartReplace : Pasteboard::CannotSmartReplace);
}

void Editor::writeImageToPasteboard(Pasteboard& board, Element&, const URL& url, const String& title)
{
    board.write(PasteboardURL { url, title });
}

// Font-only copying is unavailable on the single-face guest.
void Editor::platformCopyFont() { }
void Editor::platformPasteFont() { }
} // namespace WebCore
