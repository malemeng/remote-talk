#pragma once
#include <windows.h>
#include "protocol.h"
#include <string>
namespace rt {
enum class Gesture {None,Focus,Send,Choose,Prev,Next,TabBack,TabNext,PageUp,PageDown,Undo,Redo,Escape,Projects,NewProjectChat,Older,Newer};
inline Gesture gesture(Key k,Ms held){
    bool longer=held>=720;
    if(held<20||held>6000)return Gesture::None;
    switch(k){
        case Key::Ok:return longer?Gesture::Send:Gesture::Choose;
        case Key::Up:return longer?Gesture::PageUp:Gesture::Prev;
        case Key::Down:return longer?Gesture::PageDown:Gesture::Next;
        case Key::Left:return longer?Gesture::Undo:Gesture::TabBack;
        case Key::Right:return longer?Gesture::Redo:Gesture::TabNext;
        case Key::Back:return longer?Gesture::Escape:Gesture::Focus;
        case Key::Home:return longer?Gesture::NewProjectChat:Gesture::Projects;
        case Key::YouTube:return Gesture::Older;
        case Key::Netflix:return Gesture::Newer;
        default:return Gesture::None;
    }
}
struct CandidateBox {
    int top=0,width=0,height=0,windowH=0,windowW=0;
    bool visible=false,available=false,protectedField=false,hint=false,negative=false,multiline=false,focused=false;
};
inline int score(const CandidateBox& c){
    if(!c.visible||!c.available||c.protectedField||c.negative||c.width<95||c.height<12||c.windowH<80||c.top<0||c.top>c.windowH||c.height>c.windowH*0.55)return -1;
    // No guessing based only on the location of a single-line edit.
    if(!c.hint&&!(c.multiline&&c.top>c.windowH*0.58&&c.width>c.windowW/5))return -1;
    return (c.hint?80:0)+(c.multiline?25:0)+(c.top>c.windowH*0.6?25:0)+(c.focused?18:0)+std::min(20,20*c.width/std::max(1,c.windowW));
}
bool allowed(HWND);
bool focusComposer(HWND);
bool remember(HWND);
void forget(HWND);
bool focusedInput(HWND);
bool insertText(HWND,const std::wstring&);
std::wstring handleGesture(HWND,Gesture);
class Chord {
    bool pressed=false;
public:
    Chord()=default;
    Chord(const Chord&)=delete;
    bool press(HWND);
    void release();
    ~Chord(){release();}
};
}