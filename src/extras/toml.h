#ifndef __GTA_TOML_H__
#define __GTA_TOML_H__

// A small TOML reader and writer for the settings file the game owns.
//
// The settings are flat: [tables] of `key = value`, where a value is a quoted
// string, an integer, a float or true/false. That is all this parses and all it
// writes - no arrays, no dotted keys, no inline tables, no dates. Keeping the
// parser this small is the point: the file has no shape that needs more, and
// the game should not carry a second general purpose library for it.
//
// The reader is deliberately lenient about values: an unquoted value that is
// not a number or a boolean is taken as a string. That is how a settings file
// written before the switch to TOML (the old reVC.ini) can be read once and
// rewritten in the new format, instead of throwing the user's settings away.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include <map>
#include <string>

namespace toml
{

enum ValueType
{
	STRING,
	INTEGER,
	FLOAT,
	BOOLEAN
};

struct Value
{
	ValueType type;
	std::string text;

	Value() : type(STRING) {}
	Value(ValueType t, const std::string &s) : type(t), text(s) {}
};

typedef std::map<std::string, Value> Table;
typedef std::map<std::string, Table> Document;

inline std::string
Trim(const std::string &s)
{
	size_t start = 0;
	size_t end = s.size();
	while(start < end && isspace((unsigned char)s[start])) start++;
	while(end > start && isspace((unsigned char)s[end-1])) end--;
	return s.substr(start, end - start);
}

// Position of the first `c` outside a quoted string, or npos.
inline size_t
FindUnquoted(const std::string &s, char c)
{
	bool inString = false;
	char quote = 0;
	for(size_t i = 0; i < s.size(); i++){
		char ch = s[i];
		if(inString){
			if(ch == '\\' && quote == '"'){ i++; continue; }
			if(ch == quote) inString = false;
		}else if(ch == '"' || ch == '\''){
			inString = true;
			quote = ch;
		}else if(ch == c){
			return i;
		}
	}
	return std::string::npos;
}

// Cuts a `#` comment that is not inside a string.
inline std::string
StripComment(const std::string &line)
{
	size_t hash = FindUnquoted(line, '#');
	return hash == std::string::npos ? line : line.substr(0, hash);
}

inline std::string
Unescape(const std::string &s)
{
	std::string out;
	for(size_t i = 0; i < s.size(); i++){
		if(s[i] != '\\' || i + 1 >= s.size()){
			out += s[i];
			continue;
		}
		char c = s[++i];
		switch(c){
		case 'n': out += '\n'; break;
		case 't': out += '\t'; break;
		case 'r': out += '\r'; break;
		case '"': out += '"'; break;
		case '\\': out += '\\'; break;
		default: out += c; break;
		}
	}
	return out;
}

inline std::string
Escape(const std::string &s)
{
	std::string out;
	for(size_t i = 0; i < s.size(); i++){
		switch(s[i]){
		case '"': out += "\\\""; break;
		case '\\': out += "\\\\"; break;
		case '\n': out += "\\n"; break;
		case '\r': out += "\\r"; break;
		case '\t': out += "\\t"; break;
		default: out += s[i]; break;
		}
	}
	return out;
}

inline bool
IsIntegerText(const std::string &s)
{
	size_t i = 0;
	int digits = 0;
	if(i < s.size() && (s[i] == '+' || s[i] == '-')) i++;
	for(; i < s.size(); i++){
		if(s[i] == '_') continue;
		if(!isdigit((unsigned char)s[i])) return false;
		digits++;
	}
	return digits > 0;
}

inline bool
IsFloatText(const std::string &s)
{
	if(s.find('.') == std::string::npos && s.find('e') == std::string::npos && s.find('E') == std::string::npos)
		return false;
	char *end = NULL;
	strtod(s.c_str(), &end);
	return end && *end == '\0';
}

inline Value
ParseValue(const std::string &raw)
{
	if(raw.empty())
		return Value(STRING, "");

	if(raw.size() >= 2 && raw[0] == '"' && raw[raw.size()-1] == '"')
		return Value(STRING, Unescape(raw.substr(1, raw.size()-2)));

	if(raw.size() >= 2 && raw[0] == '\'' && raw[raw.size()-1] == '\'')
		return Value(STRING, raw.substr(1, raw.size()-2));

	if(raw == "true" || raw == "false")
		return Value(BOOLEAN, raw);

	if(IsIntegerText(raw))
		return Value(INTEGER, raw);

	if(IsFloatText(raw))
		return Value(FLOAT, raw);

	// a value from a file written before TOML, or something this parser does
	// not model: keep the text and let the reader convert it
	return Value(STRING, raw);
}

inline bool
Read(const char *path, Document &doc)
{
	FILE *f = fopen(path, "r");
	if(f == NULL)
		return false;

	std::string section;
	char buf[4096];
	while(fgets(buf, sizeof(buf), f)){
		std::string line = buf;
		while(!line.empty() && (line[line.size()-1] == '\n' || line[line.size()-1] == '\r'))
			line.erase(line.size()-1);

		std::string trimmed = Trim(line);
		if(trimmed.empty() || trimmed[0] == '#' || trimmed[0] == ';')
			continue;

		trimmed = Trim(StripComment(line));
		if(trimmed.empty())
			continue;

		if(trimmed[0] == '['){
			size_t close = trimmed.find(']');
			if(close == std::string::npos)
				continue;
			section = Trim(trimmed.substr(1, close - 1));
			doc[section];
			continue;
		}

		size_t equals = FindUnquoted(trimmed, '=');
		if(equals == std::string::npos)
			continue;

		std::string key = Trim(trimmed.substr(0, equals));
		if(key.size() >= 2 && key[0] == '"' && key[key.size()-1] == '"')
			key = Unescape(key.substr(1, key.size()-2));
		if(key.empty())
			continue;

		doc[section][key] = ParseValue(Trim(trimmed.substr(equals + 1)));
	}

	fclose(f);
	return true;
}

inline bool
Write(const char *path, const Document &doc)
{
	FILE *f = fopen(path, "w");
	if(f == NULL)
		return false;

	fprintf(f, "# reVC settings. The game rewrites this file, so comments added by hand are lost.\n");

	for(Document::const_iterator section = doc.begin(); section != doc.end(); ++section){
		if(section->second.empty())
			continue;
		fprintf(f, "\n[%s]\n", section->first.c_str());
		for(Table::const_iterator entry = section->second.begin(); entry != section->second.end(); ++entry){
			const Value &value = entry->second;
			if(value.type == STRING)
				fprintf(f, "%s = \"%s\"\n", entry->first.c_str(), Escape(value.text).c_str());
			else
				fprintf(f, "%s = %s\n", entry->first.c_str(), value.text.c_str());
		}
	}

	fclose(f);
	return true;
}

}

#endif
