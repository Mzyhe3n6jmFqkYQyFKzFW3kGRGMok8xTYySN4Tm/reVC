#include "common.h"

#include <deque>
#include <string>

#include "luaconsole.h"
#include "LuaVM.h"

#include "imgui.h"

#ifdef _WIN32
#include <windows.h>
#endif

extern void StoreIni(const char *section, const char *key, int32 value);
extern void StoreIni(const char *section, const char *key, bool value);
extern bool ReadIniIfExists(const char *section, const char *key, int32 *value);
extern bool ReadIniIfExists(const char *section, const char *key, bool *value);

// Enough to scroll back through a bad script without holding the whole log.
#define CONSOLE_MAX_LINES	2000

namespace {

struct Line
{
	std::string text;
	bool error;
};

std::deque<Line> s_lines;
bool s_open;
bool s_scrollToBottom;

char s_input[512];
std::deque<std::string> s_history;
int32 s_historyAt = -1;

int32 s_x = 420, s_y = 130;
int32 s_width = 760, s_height = 460;

void
Push(const char *text, bool error)
{
	Line line;
	line.text = text ? text : "";
	line.error = error;
	s_lines.push_back(line);
	while((int32)s_lines.size() > CONSOLE_MAX_LINES)
		s_lines.pop_front();
	s_scrollToBottom = true;
}

}	// namespace

void
CLuaConsole::AddLine(const char *line)
{
	Push(line, false);
}

void
CLuaConsole::Clear(void)
{
	s_lines.clear();
	s_scrollToBottom = true;
}

void
CLuaConsole::AddError(const char *where, const char *message)
{
	char text[600];
	snprintf(text, sizeof(text), "%s%s%s", where ? where : "",
	         where && where[0] ? ": " : "", message ? message : "");
	Push(text, true);
}

bool
CLuaConsole::IsOpen(void)
{
	return s_open;
}

void
CLuaConsole::SetOpen(bool open)
{
	s_open = open;
	if(open)
		s_scrollToBottom = true;
}

void
CLuaConsole::Toggle(void)
{
	SetOpen(!s_open);
}

void
CLuaConsole::LoadSettings(void)
{
	ReadIniIfExists("Debug", "LuaConsole", &s_open);
	ReadIniIfExists("Debug", "LuaX", &s_x);
	ReadIniIfExists("Debug", "LuaY", &s_y);
	ReadIniIfExists("Debug", "LuaWidth", &s_width);
	ReadIniIfExists("Debug", "LuaHeight", &s_height);
}

void
CLuaConsole::SaveSettings(void)
{
	int32 open = s_open;
	StoreIni("Debug", "LuaConsole", open);
	StoreIni("Debug", "LuaX", s_x);
	StoreIni("Debug", "LuaY", s_y);
	StoreIni("Debug", "LuaWidth", s_width);
	StoreIni("Debug", "LuaHeight", s_height);
}

static void
RunInput(void)
{
	char code[512];
	snprintf(code, sizeof(code), "%s", s_input);
	s_input[0] = '\0';

	char text[700];
	snprintf(text, sizeof(text), "> %s", code);
	CLuaConsole::AddLine(text);

	if(s_history.empty() || s_history.back() != code)
		s_history.push_back(code);
	if(s_history.size() > 100)
		s_history.pop_front();
	s_historyAt = -1;

	// only commands: a line of Lua is `lua <code>`
	char result[1024];
	int32 handled = CLuaVM::RunCommand(code, result, sizeof(result));
	if(handled < 0)
		CLuaConsole::AddError("console", result);
	else if(handled == 0)
		CLuaConsole::AddError("console", "unknown command, try `help`");
}

void
CLuaConsole::Process(void)
{
#ifdef _WIN32
	// ~ is not one of the keys the pad maps, so ask Windows directly
	static bool wasDown;
	bool down = (GetAsyncKeyState(VK_OEM_3) & 0x8000) != 0;
	if(down && !wasDown)
		Toggle();
	wasDown = down;
#endif
}

void
CLuaConsole::Render(void)
{
	if(!s_open)
		return;

	ImGui::SetNextWindowPos(ImVec2((float)s_x, (float)s_y), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2((float)s_width, (float)s_height), ImGuiCond_FirstUseEver);
	// the debug window often sits under it, so no text may show through
	ImGui::SetNextWindowBgAlpha(1.0f);

	bool open = true;
	if(!ImGui::Begin("Lua Console", &open, ImGuiWindowFlags_NoSavedSettings)){
		ImGui::End();
		if(!open)
			s_open = false;
		return;
	}
	ImVec2 pos = ImGui::GetWindowPos();
	ImVec2 size = ImGui::GetWindowSize();
	s_x = (int32)pos.x;
	s_y = (int32)pos.y;
	s_width = (int32)size.x;
	s_height = (int32)size.y;

	float footer = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y;
	ImGui::BeginChild("lines", ImVec2(0.0f, -footer), false, ImGuiWindowFlags_HorizontalScrollbar);
	for(size_t i = 0; i < s_lines.size(); i++){
		if(s_lines[i].error)
			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.45f, 0.40f, 1.0f));
		else if(s_lines[i].text.size() > 0 && s_lines[i].text[0] == '>')
			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.55f, 0.75f, 1.0f, 1.0f));
		else if(s_lines[i].text.size() > 0 && s_lines[i].text[0] == '<')
			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.65f, 0.95f, 0.65f, 1.0f));
		else
			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.85f, 0.85f, 0.85f, 1.0f));

		ImGui::TextUnformatted(s_lines[i].text.c_str());
		ImGui::PopStyleColor();
	}
	// Follow new output. The count is what says there is something new: by the
	// time this runs the content has already grown, so the scroll position can
	// no longer tell whether the view was at the bottom.
	static size_t drawnLines = 0;
	bool grew = drawnLines != s_lines.size();
	drawnLines = s_lines.size();
	if(grew || s_scrollToBottom){
		ImGui::SetScrollY(ImGui::GetScrollMaxY());
		s_scrollToBottom = false;
	}
	ImGui::EndChild();

	// Up and down walk the history while the line is focused.
	bool run = false;
	ImGui::SetNextItemWidth(-52.0f);
	// the hint is what makes the line visible: it is the same colour as the
	// window otherwise
	if(ImGui::InputTextWithHint("##input", "command, try `help` - or `lua 1+2`",
	                           s_input, sizeof(s_input),
	                           ImGuiInputTextFlags_EnterReturnsTrue))
		run = true;

	if(ImGui::IsItemFocused() && !ImGui::IsAnyItemActive()){
		if(ImGui::IsKeyPressed(ImGuiKey_UpArrow, false) && !s_history.empty()){
			if(s_historyAt < 0) s_historyAt = (int32)s_history.size() - 1;
			else if(s_historyAt > 0) s_historyAt--;
			snprintf(s_input, sizeof(s_input), "%s", s_history[s_historyAt].c_str());
		}
		if(ImGui::IsKeyPressed(ImGuiKey_DownArrow, false)){
			if(s_historyAt >= 0 && s_historyAt < (int32)s_history.size() - 1){
				s_historyAt++;
				snprintf(s_input, sizeof(s_input), "%s", s_history[s_historyAt].c_str());
			}else{
				s_historyAt = -1;
				s_input[0] = '\0';
			}
		}
	}

	ImGui::SameLine();
	if(ImGui::Button("Run"))
		run = true;

	if(run && s_input[0] != '\0')
		RunInput();

	ImGui::End();
	if(!open)
		s_open = false;
}
