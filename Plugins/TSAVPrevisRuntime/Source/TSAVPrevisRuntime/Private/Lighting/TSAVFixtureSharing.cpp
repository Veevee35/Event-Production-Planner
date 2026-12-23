// Copyright TSAV. All Rights Reserved.
#include "Lighting/TSAVFixtureSharing.h"
#include "TSAVGobo.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SWindow.h"
#include "Imports/TSAVFilePicker.h"
#include "Library/DMXEntityFixturePatch.h"
#include "Library/DMXEntityFixtureType.h"
#include "Lighting/TSAVArtChannels.h"
#if PLATFORM_WINDOWS
#pragma push_macro("LoadImage")
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <commdlg.h>
#include "Windows/HideWindowsPlatformTypes.h"
#pragma pop_macro("LoadImage")
#endif

namespace TSAVFixtureFiles
{
	static const TCHAR* const Controls[]={TEXT("Red"),TEXT("Green"),TEXT("Blue"),TEXT("Cyan"),TEXT("Magenta"),
		TEXT("Yellow"),TEXT("ColorAdd_W"),TEXT("ColorAdd_A"),TEXT("ColorAdd_WW"),TEXT("ColorAdd_CW"),
		TEXT("CTO"),TEXT("ColorWheel"),TEXT("Gobo"),TEXT("GoboRotation"),TEXT("GoboSpin"),TEXT("Focus")};
	static constexpr int64 MaxBytes=16*1024*1024;
	static bool Fail(FString& Error,const TCHAR* Why){ Error=Why; return false; }
	static TSharedPtr<FJsonValue> Color(const FLinearColor& C)
	{
		TArray<TSharedPtr<FJsonValue>> Values;
		for (float V:{C.R,C.G,C.B}) Values.Add(MakeShared<FJsonValueNumber>(V));
		return MakeShared<FJsonValueArray>(Values);
	}
	static bool ReadColor(const TSharedPtr<FJsonValue>& Json,FLinearColor& Out)
	{
		if (!Json || Json->Type!=EJson::Array || Json->AsArray().Num()!=3) return false;
		Out=FLinearColor::White;
		for (int32 I=0;I<3;++I)
		{
			const auto& V=Json->AsArray()[I];
			double N;
			if (!V || V->Type!=EJson::Number || !V->TryGetNumber(N) || !(N>=0 && N<=1)) return false;
			(I==0?Out.R:I==1?Out.G:Out.B)=float(N);
		}
		return true;
	}
	static bool Parse(const FString& Text,TArray<TSharedPtr<FTSAVFixturePreset>>& Out,FString& Error)
	{
		TSharedPtr<FJsonObject> Root;
		FString Kind;
		const TArray<TSharedPtr<FJsonValue>>* Entries=nullptr;
		Error=TEXT("Choose a valid Event Production Planner custom fixture file.");
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Root) || !Root ||
			!Root->TryGetStringField(TEXT("format"),Kind) || Kind!=TEXT("epp-fixtures/1") ||
			!Root->TryGetArrayField(TEXT("fixtures"),Entries) || Entries->IsEmpty() || Entries->Num()>512) return false;
		TArray<TSharedPtr<FTSAVFixturePreset>> Candidates;
		for (const auto& Item:*Entries)
		{
			Error=TEXT("Invalid fixture or color values. No profiles were loaded.");
			if (!Item || Item->Type!=EJson::Object) return false;
			const auto Row=Item->AsObject();
			auto Setup=MakeShared<FTSAVFixturePreset>();
			const TArray<TSharedPtr<FJsonValue>>* Palette=nullptr;
			const TSharedPtr<FJsonObject>* Look=nullptr;
			if (!Row->TryGetStringField(TEXT("definition"),Setup->Definition) || Setup->Definition.IsEmpty() ||
				Setup->Definition.Len()>256 || !Row->TryGetStringField(TEXT("mode"),Setup->Mode) || Setup->Mode.Len()>256 ||
				!ReadColor(Row->TryGetField(TEXT("gain")),Setup->Gain) ||
				!Row->TryGetArrayField(TEXT("colorWheel"),Palette) || Palette->Num()>256 ||
				!Row->TryGetObjectField(TEXT("look"),Look)) return false;
			for (const auto& Value:*Palette)
				if (!ReadColor(Value,Setup->Colors.AddDefaulted_GetRef())) return false;
			for (const TCHAR* Channel:Controls)
			{
				double N;
				if (!(*Look)->TryGetNumberField(Channel,N) || !(N>=0 && N<=1)) return false;
				Setup->Channels.Add(float(N));
			}
			if (!FTSAVCustomGobo::Decode(*Row,Setup->Wheel,Error)) return false;
			Candidates.Add(Setup);
		}
		Out=MoveTemp(Candidates);
		Error.Reset();
		return true;
	}
}

FTSAVFixturePreset FTSAVFixturePreset::Capture(const ATSAVDMXFixture& Fixture)
{
	FTSAVFixturePreset Result;
	Result.Definition=Fixture.FixtureDefinitionId.ToString();
	Result.Mode=Fixture.GDTFModeName;
	Result.Wheel=Fixture.CustomGobos;
	Result.Gain=Fixture.CalibrationGain;
	Result.Colors=Fixture.Optics.ColorWheel;
	for(const TCHAR* K:TSAVFixtureFiles::Controls) Result.Channels.Add(Fixture.GetPreviewChannel(FName(K)));
	return Result;
}

void FTSAVFixturePreset::Apply(ATSAVDMXFixture& Fixture) const
{
	Fixture.CustomGobos=Wheel;
	Fixture.CalibrationGain=Gain;
	Fixture.Optics.ColorWheel=Colors;
	FDMXNormalizedAttributeValueMap Values;
	int32 Index=0;
	for (const TCHAR* K:TSAVFixtureFiles::Controls) Values.Map.Add(FDMXAttributeName(FName(K)),Channels[Index++]);
	Fixture.ApplyAttributeValues(Values,true);
}

bool FTSAVFixturePreset::Save(const FString& Path,const TArray<ATSAVDMXFixture*>& Lights,FString& Error)
{
	using namespace TSAVFixtureFiles;
	if (Lights.IsEmpty() || Lights.Num()>512) return Fail(Error,TEXT("Select between 1 and 512 DMX lights."));
	const auto Root=MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("format"),TEXT("epp-fixtures/1"));
	TArray<TSharedPtr<FJsonValue>> Items;
	int64 Length=0;
	for (const auto* Head:Lights)
	{
		const auto Setup=Capture(*Head);
		for (const auto& Entry:Setup.Wheel) Length+=Entry.SVG.Len();
		if (Length>MaxBytes) return Fail(Error,TEXT("Select fewer fixtures to fit the 16 MB exchange limit."));
		const auto Row=MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("definition"),Setup.Definition);
		Row->SetStringField(TEXT("mode"),Setup.Mode);
		Row->SetField(TEXT("gain"),Color(Setup.Gain.GetClamped()));
		TArray<TSharedPtr<FJsonValue>> Palette;
		for(const auto& C:Setup.Colors) Palette.Add(Color(C.GetClamped()));
		Row->SetArrayField(TEXT("colorWheel"),MoveTemp(Palette));
		FTSAVCustomGobo::Encode(*Row,Setup.Wheel);
		const auto Look=MakeShared<FJsonObject>();
		int32 Index=0;
		for(const TCHAR* K:Controls) Look->SetNumberField(K,Setup.Channels[Index++]);
		Row->SetObjectField(TEXT("look"),Look);
		Items.Add(MakeShared<FJsonValueObject>(Row));
	}
	Root->SetArrayField(TEXT("fixtures"),MoveTemp(Items));
	FString Text;
	if (!FJsonSerializer::Serialize(Root,TJsonWriterFactory<>::Create(&Text)) || FTCHARToUTF8(*Text).Length()>MaxBytes)
		return Fail(Error,TEXT("Choose fewer fixtures to fit the 16 MB exchange limit."));
	TArray<TSharedPtr<FTSAVFixturePreset>> Check;
	if (!Parse(Text,Check,Error)) return false;
	if (!FFileHelper::SaveStringToFile(Text,*Path,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		return Fail(Error,TEXT("Could not write the fixture file. Choose a writable location."));
	return true;
}

bool FTSAVFixturePreset::Load(const FString& Path,TArray<TSharedPtr<FTSAVFixturePreset>>& Presets,FString& Error)
{
	FString Text;
	const int64 Bytes=IFileManager::Get().FileSize(*Path);
	if (Bytes<1 || Bytes>TSAVFixtureFiles::MaxBytes || !FFileHelper::LoadFileToString(Text,*Path))
		return TSAVFixtureFiles::Fail(Error,TEXT("Choose a readable .eppfixtures file up to 16 MB."));
	return TSAVFixtureFiles::Parse(Text,Presets,Error);
}

bool FTSAVFixturePreset::ReadSVG(const FString& Path,FString& SVG,FString& Error)
{
	FString Candidate;
	const int64 Bytes=IFileManager::Get().FileSize(*Path);
	if (Bytes<1 || Bytes>1024*1024 || !FFileHelper::LoadFileToString(Candidate,*Path))
		return TSAVFixtureFiles::Fail(Error,TEXT("Choose a readable SVG file up to 1 MB."));
	if (!TSAVGobo::Validate(Candidate,Error)) return false;
	SVG=MoveTemp(Candidate);
	return true;
}

bool FTSAVFixturePreset::Choose(FString& Path,bool bSVG,bool bSave,FString& Error)
{
	Error.Reset();
	if (FApp::IsUnattended()) return false;
#if PLATFORM_WINDOWS
	const auto Window=FSlateApplication::Get().GetActiveTopLevelWindow();
	WCHAR Filename[4096]={};
	OPENFILENAMEW File={};
	File.lStructSize=sizeof(File);
	if (Window && Window->GetNativeWindow()) File.hwndOwner=static_cast<HWND>(Window->GetNativeWindow()->GetOSWindowHandle());
	File.lpstrFile=Filename;
	File.nMaxFile=UE_ARRAY_COUNT(Filename);
	File.lpstrTitle=bSVG?L"Import gobo artwork":bSave?L"Export custom fixtures":L"Import custom fixtures";
	File.lpstrFilter=bSVG?L"SVG artwork\0*.svg\0":L"Event Production Planner fixtures\0*.eppfixtures\0";
	File.lpstrDefExt=bSVG?L"svg":L"eppfixtures";
	File.Flags=OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|(bSave?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
	if (!(bSave ? ::GetSaveFileNameW(&File) : ::GetOpenFileNameW(&File)))
	{
		if (::CommDlgExtendedError()) Error=TEXT("Windows could not open the file picker.");
		return false;
	}
	Path=Filename;
	return true;
#elif PLATFORM_MAC || PLATFORM_LINUX
	if (!bSave) return TSAVFiles::Choose(Path,Error);
	Path=FPaths::ProjectSavedDir()/FString::Printf(TEXT("Fixtures-%s.eppfixtures"),*FGuid::NewGuid().ToString());
	return true;
#else
	return TSAVFixtureFiles::Fail(Error,TEXT("File exchange is unavailable on this platform."));
#endif
}

#if !UE_BUILD_SHIPPING
bool FTSAVFixturePreset::Review(ATSAVDMXFixture& Fixture)
{
	auto FailAt=[](const TCHAR* Where,const FString& Why=FString()){
		UE_LOG(LogTemp,Error,TEXT("Fixture sharing failed at %s. %s"),Where,*Why);
		return false;
	};
	FDMXFixtureMode Mode;
	Mode.ModeName=TEXT("Wheel test"); Mode.bAutoChannelSpan=false; Mode.ChannelSpan=2;
	for(const TCHAR* Attribute:{TEXT("Dimmer"),TEXT("Gobo1")})
	{
		FDMXFixtureFunction Fn;
		Fn.Attribute=FDMXAttributeName(FName(Attribute));
		Fn.FunctionName=Attribute; Fn.Channel=Mode.Functions.Num()+1;
		Fn.DataType=static_cast<EDMXFixtureSignalFormat>(0);
		Mode.Functions.Add(Fn);
	}
	if (!Fixture.SetStandaloneMode(Mode,5,111)) return FailAt(TEXT("patch"));
	const FString Before=Fixture.CaptureTSAVState();
	FString Error;
	const FString Source=TEXT("<svg viewBox=\"0 0 100 100\">\n<circle cx=\"50\" cy=\"50\" r=\"30\"/></svg>");
	const FString Folder=FPaths::ProjectSavedDir()/TEXT("FixtureReviewQA");
	IFileManager::Get().MakeDirectory(*Folder,true);
	const FString Path=Folder/TEXT("Pair.eppfixtures"),Art=Folder/TEXT("Test.svg");
	FString Artwork;
	if (!FFileHelper::SaveStringToFile(Source,*Art) || !ReadSVG(Art,Artwork,Error) || Artwork!=Source)
		return FailAt(TEXT("SVG file"),Error);
	auto& Slots=Fixture.CustomGobos;
	if (!FTSAVCustomGobo::Replace(Slots,{180,195,TEXT("Dot"),Artwork},Error) ||
		FTSAVCustomGobo::Replace(Slots,{175,180,TEXT("Invalid"),Artwork},Error) ||
		!FTSAVCustomGobo::Replace(Slots,{180,195,TEXT("Dot revised"),Artwork},Error) ||
		!FTSAVCustomGobo::Replace(Slots,{196,196,TEXT("Single"),Artwork},Error) ||
		Slots.Num()!=2 || Slots[0].Name!=TEXT("Dot revised")) return FailAt(TEXT("replace / overlap"),Error);
	Fixture.CalibrationGain=FLinearColor(.75f,1.f,.84f);
	Fixture.Optics.ColorWheel[0]=FLinearColor(.23f,.76f,.48f);
	FDMXNormalizedAttributeValueMap Look;
	Look.Map.Add(FDMXAttributeName(TEXT("Red")),.37f);
	Look.Map.Add(FDMXAttributeName(TEXT("CTO")),.42f);
	for (int32 Byte:{179,180,194,195,196,197})
	{
		Look.Map.Add(FDMXAttributeName(TEXT("Gobo")),Byte/255.f);
		Fixture.ApplyAttributeValues(Look,true);
		TArray<uint8> Bytes; Bytes.SetNumZeroed(512);
		const bool Active=Byte>=180 && Byte<=196;
		if (!TSAVArtChannels::Write(Fixture,Bytes,false,Error) || Bytes[111]!=(Active?Byte:0) ||
			!!Fixture.FindCustomGobo(Byte/255.f)!=Active) return FailAt(TEXT("Art-Net byte"),Error);
	}
	Look.Map.Add(FDMXAttributeName(TEXT("Gobo")),187/255.f);
	Fixture.ApplyAttributeValues(Look,true);
	const FString After=Fixture.CaptureTSAVState();
	if (!Save(Path,{&Fixture,&Fixture},Error)) return FailAt(TEXT("export"),Error);
	auto Matches=[&]{
		return Slots.Num()==2 && Slots[0].SVG==Artwork && Fixture.FindCustomGobo(Fixture.GetPreviewChannel(TEXT("Gobo"))) &&
			FMath::IsNearlyEqual(Fixture.GetPreviewChannel(TEXT("Red")),.37f) && FMath::IsNearlyEqual(Fixture.GetPreviewChannel(TEXT("CTO")),.42f) &&
			Fixture.CalibrationGain.Equals(FLinearColor(.75f,1.f,.84f)) &&
			Fixture.Optics.ColorWheel[0].Equals(FLinearColor(.23f,.76f,.48f)) &&
			Fixture.GetFixturePatch() && Fixture.GetFixturePatch()->GetStartingChannel()==111;
	};
	if (!Fixture.RestoreTSAVState(Before) || !Slots.IsEmpty() || !Fixture.RestoreTSAVState(After) || !Matches() ||
		!Fixture.RestoreTSAVState(Before)) return FailAt(TEXT("show round trip"));
	TArray<TSharedPtr<FTSAVFixturePreset>> Profiles;
	if (!Load(Path,Profiles,Error) || Profiles.Num()!=2) return FailAt(TEXT("exchange"),Error);
	Profiles[1]->Apply(Fixture);
	if (!Matches()) return FailAt(TEXT("imported light"));
	if (TSAVFixtureFiles::Parse(TEXT("{\"format\":\"other\"}"),Profiles,Error) || Profiles.Num()!=2) return FailAt(TEXT("invalid file"));
	UE_LOG(LogTemp,Display,TEXT("TSAV_FIXTURE_SHARING_PASS slots=2 files=2 dmx=180-196 undo=1 color=1"));
	return true;
}
#endif
