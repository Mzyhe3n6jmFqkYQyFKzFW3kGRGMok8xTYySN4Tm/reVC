#ifndef __GTA_IMGUI_RW_H__
#define __GTA_IMGUI_RW_H__

struct ImDrawData;

void ImGuiRW_Init(void);
void ImGuiRW_Shutdown(void);
void ImGuiRW_NewFrame(float deltaTime, float width, float height,
                      float mouseX, float mouseY,
                      bool leftDown, bool rightDown, bool middleDown,
                      float wheel);
void ImGuiRW_RenderDrawData(ImDrawData *drawData);

#endif
