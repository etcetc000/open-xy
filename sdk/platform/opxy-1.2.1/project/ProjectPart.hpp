/// @file
/// @brief Writes a project file's JSON entries in their canonical form (docs/projects.md), and
/// notes which mods they name.
#pragma once
#include "ProjectZipWriter.hpp"

namespace opxy::platform::project_file {
class ProjectMods;

/// Writes one JSON entry after the other. The caller gives the members of an object in the order of
/// their keys. Objects and entries begin with their first member: without one, there is none.
class PartWriter {
public:
    /// @param zip Where the entries go.
    /// @param mods Receives the mods that mod() names.
    PartWriter(ZipWriter& zip, ProjectMods& mods) : zip_(zip), mods_(mods)
    {
    }
    /// Start an entry.
    /// @param name Its name in the file. The text stays where it is until the file is done.
    void begin(const char* name);
    /// End the entry.
    /// @return Whether there is one.
    bool end();
    /// Whether the entry has a member.
    /// @return True when it has.
    [[nodiscard]] bool written() const
    {
        return written_;
    }
    /// Say that the data that follows is a mod's.
    /// @param id Its ID, ended by a NUL.
    /// @param itself Whether the mod writes the data itself, not the service that kept it.
    void mod(const char* id, bool itself);
    /// Start an object.
    /// @param key Its key, or null for one in a list. The text stays where it is until close().
    void open(const char* key);
    /// Start a list of objects.
    /// @param key Its key.
    void openList(const char* key)
    {
        open(key);
        levels_[depth_ - 1].bracket = '[';
    }
    /// End the object or list opened last.
    /// @return Whether it had a member and is there.
    bool close();
    /// Write an object without members.
    /// @param key Its key.
    void empty(const char* key)
    {
        value(key, "{}");
    }
    /// Write a number.
    /// @param key Its key.
    /// @param value It.
    void number(const char* key, u32 value);
    /// Write a text.
    /// @param key Its key.
    /// @param text It, in UTF-8, ended by a NUL.
    void text(const char* key, const char* text);
    /// Write a value that is JSON already.
    /// @param key Its key.
    /// @param json The value.
    void value(const char* key, const char* json);
    /// Write bytes in base64.
    /// @param key Their key.
    /// @param data Them.
    /// @param count How many.
    void bytes(const char* key, const void* data, u32 count);
    /// Start bytes that come one by one.
    /// @param key Their key.
    void beginBytes(const char* key);
    /// Add one of the bytes that come one by one.
    /// @param value It.
    void byte(unsigned char value);
    /// End the bytes that came one by one.
    void endBytes();

private:
    /// An object or list that was opened.
    struct Level {
        /// Its key, or null.
        const char* key;
        /// What it starts with.
        char bracket;
    };
    /// The deepest a part of ours nests.
    static constexpr u32 kDepth = 5;
    /// Characters written to the file at once.
    static constexpr u32 kTextBytes = 512;

    /// Write what comes in front of a value, and of the objects around it that begin with it.
    /// @param key The value's key.
    void member(const char* key);
    /// Write a comma when it needs one, a new line and a key.
    /// @param key The key, or null for a value in a list.
    void start(const char* key);
    /// Start a line in the innermost object that has begun.
    void line();
    /// Write a number.
    /// @param value It.
    void digits(u32 value);
    /// Write a character of a text.
    /// @param text The text.
    /// @param at Where the character starts. It moves to the next.
    /// @param length The text's bytes.
    void character(const char* text, u32& at, u32 length);
    /// Write a character as Python's json does: by its letter where it has one, else by its number.
    /// @param code The character.
    void escape(u32 code);
    /// Write three bytes in base64, with padding for those that are missing.
    void group();
    /// Write a text of ours as it is.
    /// @param text The text.
    void put(const char* text);
    /// Write a character as it is.
    /// @param c The character.
    void put(char c);
    /// Give the characters written so far to the file.
    void flush();

    /// The file.
    ZipWriter& zip_;
    /// The mods in it.
    ProjectMods& mods_;
    /// The entry's name.
    const char* entry_ = nullptr;
    /// The objects and lists around the next member.
    Level levels_[kDepth] = {};
    /// How many.
    u32 depth_ = 0;
    /// How many of them have begun.
    u32 opened_ = 0;
    /// Whether the entry has a member.
    bool written_ = false;
    /// Whether the next member needs a comma in front.
    bool more_ = false;
    /// Bytes waiting for base64.
    u32 bits_ = 0;
    /// How many.
    u32 held_ = 0;
    /// Characters waiting for the file.
    char text_[kTextBytes] = {};
    /// How many.
    u32 length_ = 0;
};
} // namespace opxy::platform::project_file
