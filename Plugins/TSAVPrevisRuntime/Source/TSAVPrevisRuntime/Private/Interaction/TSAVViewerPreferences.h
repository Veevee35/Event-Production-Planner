// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "InputCoreTypes.h"

enum class ETSAVViewerKey : uint8
{
	Forward,Back,Left,Right,Lower,Raise,
	Frame,Home,Translate,Rotate,Scale,Space,DeleteObject,InsertObject,
	Duplicate,Undo,Redo,Save,Open,Count
};

// Navigation, editing and Ctrl shortcuts are separate input contexts. A key can
// be shared between them (e.g. S to fly back, Ctrl+S to save), never within one.
struct FTSAVViewerPreferences
{
	static constexpr int32 Count=int32(ETSAVViewerKey::Count);
	float Speed=2400, Fov=90, Mouse=1, Scroll=1;
	bool bInvert=false, bBuilder=true, bSharpVideo=false;

	FTSAVViewerPreferences();
	static const FTSAVViewerPreferences& Get();
	void Save() const;
	FKey Key(ETSAVViewerKey Id) const {return Keys[int32(Id)];}
	FString Label(ETSAVViewerKey Id) const;
	static const TCHAR* Title(ETSAVViewerKey Id);
	static const TArray<FKey>& Options();
	bool Assign(ETSAVViewerKey Id,FKey Input);
	void ResetKeys();
private:
	FKey Keys[Count];
	static FTSAVViewerPreferences& Current();
};
