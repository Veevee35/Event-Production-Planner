// Copyright TSAV. All Rights Reserved.
#include "UI/STSAVProduction.h"
#include "UI/TSAVCalculation.h"
#include "Core/TSAVUnits.h"
#include "Lighting/TSAVBasicLights.h"
#include "Lighting/TSAVLightTools.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "EngineUtils.h"
#include "TSAVDMXFixture.h"
#include "Widgets/Layout/SWrapBox.h"

namespace TSAVFocusPositions
{
	static AActor* Locate(UWorld* World,FGuid Id)
	{
		if(!World || !Id.IsValid()) return nullptr;
		for(TActorIterator<AActor> It(World);It;++It)
			if(auto* Meta=It->FindComponentByClass<UTSAVSceneObjectComponent>();Meta && Meta->ObjectId==Id) return *It;
		return nullptr;
	}
	static FString Point(FVector V)
	{
		return FString::Printf(TEXT("%.2f, %.2f, %.2f %s"),TSAVUnits::ToDisplay(V.X),TSAVUnits::ToDisplay(V.Y),TSAVUnits::ToDisplay(V.Z),TSAVUnits::DistanceUnit());
	}
}

bool STSAVProduction::ReadMark()
{
	FVector Draft;
	Mark.Name=TitleField->GetText().ToString().TrimStartAndEnd();
	if(Mark.Name.IsEmpty() || Mark.Name.Len()>80){Message=TEXT("Use a mark name of 1 to 80 characters.");return false;}
	for(int I=0;I<3;++I)
	{
		double N;
		if(!TSAVCalc::Evaluate(Axes[I]->GetText().ToString(),TSAVUnits::ToDisplay(Target[I]),N) ||
			FMath::Abs(TSAVUnits::ToCm(N))>1.e8){Message=TEXT("Check the target coordinates.");return false;}
		Draft[I]=TSAVUnits::ToCm(N);
	}
	auto* Anchor=TSAVFocusPositions::Locate(World(),Mark.Anchor);
	if(Mark.Anchor.IsValid() && !Anchor){Message=TEXT("Linked object missing. Release the link or choose a new object.");return false;}
	Target=Draft;
	for(int I=0;I<3;++I)Axes[I]->SetText(FText::FromString(TSAVUnits::Number(TSAVUnits::ToDisplay(Target[I]),6)));
	Mark.LocalOffset=Anchor?Anchor->GetActorTransform().InverseTransformPosition(Target):FVector::ZeroVector;
	return true;
}

void STSAVProduction::Positions()
{
	using namespace TSAVFocusPositions;
	auto* W=World();
	if(!W) return;
	Body->ClearChildren();
	PreviewKey.Reset();
	auto* Show=ATSAVLightingShow::Find(W);
	auto Library=SNew(SWrapBox).UseAllottedSize(true);
	Library->AddSlot().Padding(0,0,6,5)[Button(TEXT("+ New mark"),[this]{
		Mark={};Target=FVector::ZeroVector;Message.Reset();ConfirmDelete=false;Positions();
	},TSAVDialog::Action)];
	if(Show)for(const auto& Entry:Show->GetData().FocusMarks)
	{
		Library->AddSlot().Padding(0,0,6,5)[Button(Entry.Name,[this,Entry]{
			Mark=Entry;
			auto* Actor=Locate(World(),Mark.Anchor);
			Target=Actor?Actor->GetActorTransform().TransformPosition(Mark.LocalOffset):Mark.LastPosition;
			Message.Reset();ConfirmDelete=false;Positions();
		},Mark.Id==Entry.Id?TSAVDialog::Action:TSAVDialog::Surface)];
	}
	Body->AddSlot()[Library];
	auto Fields=SNew(SHorizontalBox);
	Fields->AddSlot().FillWidth(1.6f).Padding(0,0,8,0)[SAssignNew(TitleField,SEditableTextBox).Style(TSAVDialog::FieldStyle())
		.HintText(FText::FromString(TEXT("Name, e.g. Lectern key"))).Text(FText::FromString(Mark.Name))];
	for(int I=0;I<3;++I)
		Fields->AddSlot().FillWidth(1).Padding(0,0,8,0)[SAssignNew(Axes[I],SEditableTextBox).Style(TSAVDialog::FieldStyle())
			.Text(FText::FromString(TSAVUnits::Number(TSAVUnits::ToDisplay(Target[I]),6)))];
	Body->AddSlot().Padding(0,10,0,6)[Label(FString(TEXT("Mark name      /      World X, Y, height in "))+TSAVUnits::DistanceUnit(),TSAVDialog::Muted)];
	Body->AddSlot()[Fields];
	auto Links=SNew(SHorizontalBox);
	Links->AddSlot().AutoWidth().Padding(0,0,6,0)[Button(TEXT("Link to selection"),[this]{
		auto* Actor=Selected();
		auto* Meta=Actor?Actor->FindComponentByClass<UTSAVSceneObjectComponent>():nullptr;
		if(!Meta || !Meta->ObjectId.IsValid()){Message=TEXT("Select a stage object in the viewer before opening Focus positions.");return;}
		Mark.Anchor=Meta->ObjectId;
		if(Mark.Id.IsValid()) Mark.Name=TitleField->GetText().ToString();
		else if(TitleField->GetText().IsEmpty())Mark.Name=Meta->DisplayName.ToString();
		else Mark.Name=TitleField->GetText().ToString();
		Target=Actor->GetActorLocation();
		Message=TEXT("Object origin selected. Adjust height to the desired focus point before saving.");
		Positions();
	})];
	if(Mark.Anchor.IsValid())
	{
		Links->AddSlot().AutoWidth().Padding(0,0,8,0)[Button(TEXT("Release link"),[this]{
			Mark.Anchor.Invalidate();Mark.Name=TitleField->GetText().ToString();ReadMark();Positions();
		})];
		auto* Actor=Locate(W,Mark.Anchor);
		Links->AddSlot().FillWidth(1).VAlign(VAlign_Center)[Label(Actor?Actor->FindComponentByClass<UTSAVSceneObjectComponent>()->DisplayName.ToString():FString(TEXT("Linked object missing")),TSAVDialog::WarmAccent)];
	}
	Body->AddSlot().Padding(0,8,0,7)[Links];
	Body->AddSlot()[Label(TEXT("Link a lectern or other stage object to retain an offset. Reopen the mark after moving it, then preview the change before aiming."),TSAVDialog::Muted,10)];
	Body->AddSlot().Padding(0,14,0,6)[Label(TEXT("Fixture groups"),TSAVDialog::Accent,12)];
	auto Groups=SNew(SWrapBox).UseAllottedSize(true);
	auto GroupButton=[&](int32 Number,const FString& Name){
		const bool Bound=Mark.Groups.Contains(Number);
		Groups->AddSlot().Padding(0,0,6,5)[Button(FString::Printf(TEXT("%s%d   %s"),Bound?TEXT("[x]  "):TEXT(""),Number,*Name),[this,Number]{
			Mark.Name=TitleField->GetText().ToString();
			if(!Mark.Name.TrimStartAndEnd().IsEmpty() && !ReadMark())return;
			if(!Mark.Groups.Remove(Number))Mark.Groups.Add(Number);
			Positions();
		},Bound?TSAVDialog::Action:TSAVDialog::Surface)];
	};
	TSet<int32> Present;
	if(Show)for(const auto& Group:Show->GetData().Groups){Present.Add(Group.Number);GroupButton(Group.Number,Group.Name);}
	for(int32 Number:Mark.Groups)if(!Present.Contains(Number))GroupButton(Number,TEXT("Missing group"));
	if(!Present.Num())Body->AddSlot()[Label(TEXT("Create groups in Light console to bind lights to a mark. You can save a position now."),TSAVDialog::Muted,10)];
	Body->AddSlot()[Groups];
	auto Actions=SNew(SHorizontalBox);
	Actions->AddSlot().AutoWidth()[Button(TEXT("Save mark"),[this]{
		if(!ReadMark())return;
		auto Candidate=Mark;
		if(!Candidate.Id.IsValid())Candidate.Id=FGuid::NewGuid();
		Candidate.LastPosition=Target;
		auto* Current=ATSAVLightingShow::Find(World(),true);
		if(!Current || !Current->StoreFocusMark(Candidate)){Message=TEXT("Use a unique name and valid stage coordinates.");return;}
		Mark=Candidate;
		Message=TEXT("Mark and groups saved. No lights moved.");
		Positions();
	},TSAVDialog::Action)];
	Actions->AddSlot().AutoWidth().Padding(7,0)[Button(TEXT("Preview aim"),[this]{ReviewAim(false);},TSAVDialog::Action)];
	if(Mark.Id.IsValid())
		Actions->AddSlot().AutoWidth()[Button(ConfirmDelete?TEXT("Confirm deletion"):TEXT("Remove mark"),[this]{
			if(!ConfirmDelete){ConfirmDelete=true;Positions();return;}
			if(auto* Current=ATSAVLightingShow::Find(World()))Current->RemoveFocusMark(Mark.Id);
			ConfirmDelete=false; Mark={};Target=FVector::ZeroVector;Message=TEXT("Mark removed. Fixture focus unchanged.");Positions();
		},TSAVDialog::Danger)];
	Body->AddSlot().Padding(0,10,0,7)[Actions];
	Body->AddSlot()[SAssignNew(Preview,SVerticalBox)];
}

void STSAVProduction::ReviewAim(bool Apply)
{
	using namespace TSAVFocusPositions;
	auto* W=World();
	auto* Show=W?ATSAVLightingShow::Find(W):nullptr;
	if(!Show || Mark.Groups.IsEmpty()){Message=TEXT("Select at least one lighting group.");return;}
	if(!ReadMark())return;
	if(!Mark.Id.IsValid()){Message=TEXT("Save this mark first.");return;}
	auto* Saved=Show->GetData().FocusMarks.FindByPredicate([this](const auto& Entry){return Entry.Id==Mark.Id;});
	if(!Saved || Saved->Name!=Mark.Name || Saved->Groups!=Mark.Groups || Saved->Anchor!=Mark.Anchor)
	{Message=TEXT("Save the updated mark and group choices before previewing.");return;}
	TSet<FGuid> Ids;
	for(const auto& Group:Show->GetData().Groups)if(Mark.Groups.Contains(Group.Number))Ids.Append(Group.Fixtures);
	TArray<AActor*> Lights;
	FString Signature=FString::Printf(TEXT("%.8f,%.8f,%.8f"),Target.X,Target.Y,Target.Z);
	TArray<FString> Report;
	for(TActorIterator<AActor> It(W);It;++It)
	{
		auto* FocusIdentity=It->FindComponentByClass<UTSAVSceneObjectComponent>();
		if(!FocusIdentity || !Ids.Contains(FocusIdentity->ObjectId) || FocusIdentity->bLocked || !FocusIdentity->bVisible || It->IsHidden())continue;
		const auto* Head=Cast<ATSAVDMXFixture>(*It);
		if(Head && !Head->ProjectsBeam())continue;
		if(!Head && (!It->IsA<ATSAVBasicLight>() || It->IsA<ATSAVBasicPoint>()))continue;
		FString Method=TEXT("adjust mount");
		if(Head && (Head->IsPerimeterMount() || !FMath::IsNearlyEqual(Head->PanMinDegrees,Head->PanMaxDegrees) ||
			!FMath::IsNearlyEqual(Head->TiltMinDegrees,Head->TiltMaxDegrees)))
		{
			float Pan=0,Tilt=0;double Error=0;
			if(!Head->SolvePreviewAim(Target,Pan,Tilt,Error))continue;
			Method=FString::Printf(TEXT("pan %.1f%%    tilt %.1f%%"),Pan*100,Tilt*100);
		}
		else if(Head && Head->HasFixedFloorAim())Method=TEXT("floor aim");
		Signature+=FocusIdentity->ObjectId.ToString()+It->GetActorTransform().ToString()+Method;
		Lights.Add(*It);
		Report.Add(FocusIdentity->DisplayName.ToString()+TEXT("    /    ")+Method);
	}
	if(Apply && PreviewKey==Signature && Lights.Num())
	{
		const auto Count=TSAVLightTools::AimGroup(Lights,Target,Message);
		if(Count>0){Mark.LastPosition=Target;Show->StoreFocusMark(Mark);}
		Positions();
		return;
	}
	Message=Apply?TEXT("The preview changed. Check the targets before applying."):FString();
	PreviewKey=Signature;
	Preview->ClearChildren();
	const auto Summary=FString::Printf(TEXT("%s   to   %s     /     %d of %d lights ready"),*Point(Mark.LastPosition),*Point(Target),Lights.Num(),Ids.Num());
	Preview->AddSlot().AutoHeight().Padding(0,5)[Label(Summary,TSAVDialog::Accent,11)];
	if(Lights.Num()<Ids.Num())Preview->AddSlot().AutoHeight()[Label(TEXT("Skipped missing, hidden, locked, non-directional or out-of-travel fixtures."),TSAVDialog::WarmAccent,10)];
	if(Lights.Num())Preview->AddSlot().AutoHeight().HAlign(HAlign_Left).Padding(0,6)[Button(TEXT("Approve aim for listed fixtures"),[this]{ReviewAim(true);},TSAVDialog::Action)];
	for(const auto& Line:Report)Preview->AddSlot().AutoHeight()[Label(Line,TSAVDialog::Muted,10)];
}
