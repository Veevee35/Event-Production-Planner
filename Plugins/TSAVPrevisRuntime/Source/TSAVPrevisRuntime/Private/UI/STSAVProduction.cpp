// Copyright TSAV. All Rights Reserved.
#include "UI/STSAVProduction.h"
#include "Project/TSAVPlanningSubsystem.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "Interaction/TSAVSelectionSubsystem.h"
#include "Rigging/TSAVF34.h"
#include "Scene/TSAVEventBuilder.h"
#include "Video/TSAVCameraActor.h"
#include "TSAVDMXFixture.h"
#include "TSAVLEDWall.h"
#include "TSAVVideoSwitcher.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SSeparator.h"

namespace TSAVFinder
{
	using A=ETSAVMenuAction;
	enum class Need {None,Object,Camera,Riser,Wall,Truss,Feed,Switcher,Lights};
	struct FEntry {const TCHAR *Area,*Name,*Path,*Terms;A Action;Need Requirement;};
	static const FEntry Directory[]={
#include "UI/TSAVToolCatalog.inl"
	};

	template<class T> static bool Exists(UWorld* World)
	{
		if (!World) return false;
		for (TActorIterator<T> It(World);It;++It) return true;
		return false;
	}
}

void UTSAVMainWidget::ShowProduction(ETSAVMenuAction Action)
{
	auto* View=GetWorld()->GetGameViewport();
	if (!View || IsModalOpen() || IsPresenting() || IsExportingImage()) return;
	ProductionOverlay=SNew(STSAVProduction).Owner(this).Page(Action);
	View->AddViewportWidgetContent(ProductionOverlay.ToSharedRef(),240);
	if(!FApp::IsUnattended())
	{
		if(ProductionOverlay->Search) FSlateApplication::Get().SetKeyboardFocus(ProductionOverlay->Search);
		else FSlateApplication::Get().SetKeyboardFocus(ProductionOverlay);
	}
}
void UTSAVMainWidget::CloseProduction()
{
	if (!ProductionOverlay) return;
	if (GetWorld()) if(auto* View=GetWorld()->GetGameViewport())
		View->RemoveViewportWidgetContent(ProductionOverlay.ToSharedRef());
	ProductionOverlay.Reset();
	if(!FApp::IsUnattended() && FSlateApplication::IsInitialized())
		FSlateApplication::Get().SetUserFocusToGameViewport(0);
}

UWorld* STSAVProduction::World() const {return Host.IsValid()?Host->GetWorld():nullptr;}
AActor* STSAVProduction::Selected() const
{
	auto* Player=Host.IsValid()?Host->GetOwningLocalPlayer():nullptr;
	auto* Selection=Player?Player->GetSubsystem<UTSAVSelectionSubsystem>():nullptr;
	return Selection?Selection->GetPrimarySelection():nullptr;
}
FReply STSAVProduction::OnKeyDown(const FGeometry&,const FKeyEvent& Event)
{
	if (Event.GetKey()==EKeys::Escape) Close();
	return FReply::Handled();
}
void STSAVProduction::Close()
{
	if(Host.IsValid()) Host->CloseProduction();
}

TSharedRef<STextBlock> STSAVProduction::Label(const FString& Text,FLinearColor Color,int32 FontSize)
{
	return SNew(STextBlock).Text(FText::FromString(Text)).ColorAndOpacity(Color)
		.Font(FCoreStyle::GetDefaultFontStyle(FontSize>=12?"Bold":"Regular",FontSize)).AutoWrapText(true);
}
TSharedRef<SButton> STSAVProduction::Button(const FString& Text,TFunction<void()> Action,FLinearColor Color)
{
	return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(Color)
		.ContentPadding(FMargin(12,8)).HAlign(HAlign_Center).VAlign(VAlign_Center)
		.OnClicked_Lambda([Action=MoveTemp(Action)]{Action();return FReply::Handled();})
		[Label(Text,TSAVDialog::Label,10)];
}
void STSAVProduction::Construct(const FArguments& Args)
{
	Host=Args._Owner;
	const auto Page=Args._Page;
	const bool Finder=Page==ETSAVMenuAction::FindTool;
	const auto* Title=Finder?TEXT("Find a tool"):Page==ETSAVMenuAction::OutputReview?TEXT("Show outputs"):TEXT("Focus positions");
	auto Stack=SNew(SVerticalBox);
	ChildSlot[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(0,0,0,.64f))
		.Padding(24).HAlign(HAlign_Center).VAlign(VAlign_Center)
		[SNew(SBox).WidthOverride(810).HeightOverride(608)
		[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(TSAVDialog::Panel).Padding(22)[Stack]]]];
	Stack->AddSlot().AutoHeight().Padding(0,0,0,12)[SNew(SHorizontalBox)
		+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Label(Title,TSAVDialog::Label,18)]
		+SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Close   /   Esc"),[this]{Close();})]];
	if (Finder)
        Stack->AddSlot().AutoHeight().Padding(0,0,0,8)[Button(TEXT("Search bookings, equipment, crew and cables in Operations"),[this]{
            auto* Game=World()?World()->GetGameInstance():nullptr;
            if(auto* Desk=Game?Game->GetSubsystem<UTSAVPlanningSubsystem>():nullptr)
            {Desk->OpenSchedule(false,TEXT("search65"));Close();}
        })];
    if (Finder)
        Stack->AddSlot().AutoHeight().Padding(0,0,0,10)[SAssignNew(Search,SEditableTextBox)
			.Style(TSAVDialog::FieldStyle()).Padding(FMargin(12,9))
			.HintText(FText::FromString(TEXT("Search by task or menu path, e.g. aim, pixel map, focus or cable labels")))
			.OnTextChanged_Lambda([this](const FText& Value){if(Body) Results(Value.ToString());})];
	Stack->AddSlot().FillHeight(1)[SAssignNew(Body,SScrollBox)];
	Stack->AddSlot().AutoHeight().Padding(0,8,0,0)[SNew(STextBlock).ColorAndOpacity(TSAVDialog::WarmAccent)
		.Text_Lambda([this]{return FText::FromString(Message);}).AutoWrapText(true)];
	if (Finder) Results(FString());
	else if (Page==ETSAVMenuAction::OutputReview) Outputs();
	else Positions();
}
void STSAVProduction::Results(const FString& Query)
{
	using namespace TSAVFinder;
	Body->ClearChildren();
	Body->ScrollToStart();
	const auto* Object=Selected();
	const auto* Piece=Cast<ATSAVEventScenery>(Object);
	const bool HasCamera=Exists<ATSAVCameraActor>(World()),HasSwitcher=Exists<ATSAVVideoSwitcher>(World());
	const bool HasLights=Exists<ATSAVDMXFixture>(World());
	const auto Missing=[&](Need Requirement)->FString{
		switch(Requirement)
		{
		case Need::Object:if(!Object)return TEXT("Select an object in the room.");break;
		case Need::Camera:if(!Cast<ATSAVCameraActor>(Object))return TEXT("Select a camera in the room.");break;
		case Need::Riser:if(!Piece || Piece->GetSettings().Kind!=ETSAVEventPiece::CameraRiser)return TEXT("Select a camera riser.");break;
		case Need::Truss:if(!Cast<ATSAVF34Rig>(Object))return TEXT("Select an F34 truss.");break;
		case Need::Wall:if(!Cast<ATSAVLEDWall>(Object))return TEXT("Select an LED wall or create one in the configurator.");break;
		case Need::Lights:if(!HasLights)return TEXT("Add a fixture to the show.");break;
		case Need::Feed:if(!HasCamera)return TEXT("Add a video camera first."); [[fallthrough]];
		case Need::Switcher:if(!HasSwitcher)return TEXT("Add a video switcher first.");break;
		default:break;
		}
		return {};
	};
	TArray<FString> Words;
	Query.ParseIntoArrayWS(Words);
	TArray<const FEntry*> Hits,Others;
	for (const auto& Entry:Directory)
	{
		const FString Title=FString(Entry.Area)+TEXT(" ")+Entry.Name;
		const FString Index=Title+TEXT(" ")+Entry.Path+TEXT(" ")+Entry.Terms;
		if(Words.ContainsByPredicate([&](const auto& Term){return !Index.Contains(Term);})) continue;
		if(Words.ContainsByPredicate([&](const auto& Term){return !Title.Contains(Term);}))Others.Add(&Entry);
		else Hits.Add(&Entry);
	}
	Hits.Append(Others);
	MatchCount=Hits.Num();
	Message=Hits.IsEmpty()?TEXT("No matches. Try a shorter task or a department name."):
		FString::Printf(TEXT("%d tools   /   Open goes to the relevant panel. Menu paths show the remaining steps."),Hits.Num());
	for(const auto* Entry:Hits)
	{
		const auto Reason=Missing(Entry->Requirement);
		auto Details=SNew(SVerticalBox);
		Details->AddSlot().AutoHeight()[Label(FString(Entry->Area)+TEXT("   /   ")+Entry->Name,TSAVDialog::Label,12)];
		Details->AddSlot().AutoHeight().Padding(0,3)[Label(Entry->Path,TSAVDialog::Accent,10)];
		Details->AddSlot().AutoHeight()[Label(Reason.IsEmpty()?FString(Entry->Terms):Reason,
			Reason.IsEmpty()?TSAVDialog::Muted:TSAVDialog::WarmAccent,10)];
		auto Row=SNew(SHorizontalBox);
		Row->AddSlot().FillWidth(1).Padding(0,0,12,0)[Details];
		const auto Action=Entry->Action;
		if(Action!=A::FindTool && Reason.IsEmpty())
			Row->AddSlot().AutoWidth().VAlign(VAlign_Center)[Button(TEXT("Open"),[HostPtr=Host,Action]{
				if(auto* Owner=HostPtr.Get()){Owner->CloseProduction();Owner->LightingAction(Action);}
			},TSAVDialog::Action)];
		Body->AddSlot().Padding(0,6,10,8)[Row];
		Body->AddSlot()[SNew(SSeparator)];
	}
}
