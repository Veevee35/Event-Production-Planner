// Copyright TSAV. All Rights Reserved.
#include "UI/TSAVProjectBrowserWidget.h"

#include "TSAVDialogStyle.h"
#include "TSAVWindowButtons.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "InputCoreTypes.h"
#include "Interaction/TSAVPlayerController.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/Paths.h"
#include "Project/TSAVProjectSubsystem.h"
#include "Styling/CoreStyle.h"
#include "TimerManager.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TSAVProjectBrowserWidget)

namespace TSAVProjects
{
	static TArray<TWeakObjectPtr<UTSAVProjectBrowserWidget>> Browsers;
	const FLinearColor Ink(0.88f, 0.93f, 0.99f);
	const FLinearColor Hint(0.53f, 0.66f, 0.78f);
	const FLinearColor Accent(0.11f, 0.74f, 0.94f);
	const FLinearColor Warning(1.0f, 0.65f, 0.25f);
	const FLinearColor Background(0.021f, 0.033f, 0.055f);
	const FLinearColor Card(0.043f, 0.064f, 0.094f);
	const FLinearColor Secondary(0.076f, 0.116f, 0.172f);

	TSharedRef<STextBlock> Label(const FString& Value, int32 Size = 11, FLinearColor Tint = Ink, bool bBold = false)
	{
		return SNew(STextBlock).Text(FText::FromString(Value)).ColorAndOpacity(Tint)
			.Font(FCoreStyle::GetDefaultFontStyle(bBold ? TEXT("Bold") : TEXT("Regular"), Size));
	}

	TSharedRef<SWidget> Button(const FString& Value, TFunction<void()> Function, FLinearColor Tint = Secondary)
	{
		return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(Tint).HAlign(HAlign_Center).VAlign(VAlign_Center)
			.ContentPadding(FMargin(14, 8))
			.OnClicked_Lambda([Function = MoveTemp(Function)]() { Function(); return FReply::Handled(); })
			[Label(Value, 11, Tint == Secondary ? Ink : Background, true)];
	}

	const FSlateBrush* Brush() { return FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")); }

	void StartOrQuit(APlayerController* Player, ETSAVProjectAction Action, UTSAVProjectSubsystem* Project)
	{
		if (Action == ETSAVProjectAction::Quit)
		{
			Project->MarkDirty(false); // Explicit discard must not reopen the window-close prompt.
			UKismetSystemLibrary::QuitGame(Player, Player, EQuitPreference::Quit, false);
		}
		else
		{
			Project->NewProject();
			if (auto* Controller = Cast<ATSAVPlayerController>(Player)) Controller->ViewAngle();
		}
	}

	struct FFile
	{
		FString Path;
		FDateTime Modified;
		bool bHasBackup = false;
		bool bDraft = false;
	};

	/** One modal owns all confirmations so a click can never fall through to the viewport. */
	class SProjectBrowser final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SProjectBrowser) {}
			SLATE_ARGUMENT(APlayerController*, Player)
			SLATE_ARGUMENT(ETSAVProjectAction, Action)
			SLATE_EVENT(FSimpleDelegate, OnCancel)
			SLATE_EVENT(FSimpleDelegate, OnComplete)
		SLATE_END_ARGS()

		void Construct(const FArguments& Args)
		{
			Player = Args._Player;
			Project = Player->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
			OnCancel = Args._OnCancel;
			OnComplete = Args._OnComplete;
			Action = Args._Action;
			Directory = UTSAVProjectSubsystem::GetProjectsDirectory();
			Name = Project->GetProjectName();
			if (Name == TEXT("Untitled Show") && Project->GetCurrentProjectPath().IsEmpty()) Name.Reset();
			bProtect = Action == ETSAVProjectAction::Quit || Action == ETSAVProjectAction::New;
			if (Action == ETSAVProjectAction::Save)
				Message = TEXT("Could not save this file. Check write access and free space, or save under another name.");

			ChildSlot
			[
				SNew(SBorder).BorderImage(Brush()).BorderBackgroundColor(FLinearColor(0.004f, 0.009f, 0.017f, 0.83f))
				.Padding(14)
				.OnMouseButtonDown_Lambda([](const FGeometry&, const FPointerEvent&) { return FReply::Handled(); })
				[SNew(SScaleBox).Stretch(EStretch::ScaleToFit).StretchDirection(EStretchDirection::DownOnly)
				[
					SNew(SBox).WidthOverride(745).MaxDesiredHeight(610)
					[
						SNew(SBorder).BorderImage(Brush()).BorderBackgroundColor(Background).Padding(24)
						[
							SNew(SVerticalBox)
							+SVerticalBox::Slot().AutoHeight()
							[
								SNew(SHorizontalBox)
								+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
								[
									SNew(STextBlock).ColorAndOpacity(Ink).Font(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 21))
										.Text_Lambda([this] { return FText::FromString(Title()); })
								]
								+SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Cancel"), [this] { OnCancel.ExecuteIfBound(); })]
							]
							+SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 16)
							[
								SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(Hint)
									.Text_Lambda([this] { return FText::FromString(Explanation()); })
							]
							+SVerticalBox::Slot().AutoHeight()
							[
								SNew(SHorizontalBox).Visibility_Lambda([this] { return ShowName() ? EVisibility::Visible : EVisibility::Collapsed; })
								+SHorizontalBox::Slot().FillWidth(1)
								[
									SAssignNew(NameInput, SEditableTextBox).Style(TSAVDialog::FieldStyle()).Text(FText::FromString(Name)).HintText(FText::FromString(TEXT("Event name")))
										.Padding(FMargin(12, 8)).Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 13))
										.ForegroundColor(Ink).FocusedForegroundColor(Ink).BackgroundColor(Secondary)
										.SelectAllTextWhenFocused(true).ClearKeyboardFocusOnCommit(false)
										.OnTextChanged_Lambda([this](const FText& Text) { Name = Text.ToString(); Message.Reset(); bReplace = false; })
										.OnTextCommitted_Lambda([this](const FText&, ETextCommit::Type Type)
										{
											if (Type == ETextCommit::OnEnter && !bReplace) Save();
										})
								]
								+SHorizontalBox::Slot().AutoWidth().Padding(10, 0, 0, 0)
								[
									SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(Accent).ContentPadding(FMargin(18, 8)).VAlign(VAlign_Center)
										.OnClicked_Lambda([this] { Save(); return FReply::Handled(); })
										[
											SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 11)).ColorAndOpacity(Background)
											.Text_Lambda([this] { return FText::FromString(bReplace ? TEXT("Replace file") : bProtect ? TEXT("Save and continue") : TEXT("Save event")); })
										]
								]
							]
							+SVerticalBox::Slot().AutoHeight()
							[
								SNew(SBox).Padding(FMargin(0, 10, 0, 0)).Visibility_Lambda([this] { return Message.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
								[
									SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(Warning).Text_Lambda([this] { return FText::FromString(Message); })
								]
							]
							+SVerticalBox::Slot().AutoHeight()
							[
								SNew(SHorizontalBox).Visibility_Lambda([this] { return bProtect ? EVisibility::Visible : EVisibility::Collapsed; })
								+SHorizontalBox::Slot().AutoWidth().Padding(0, 20, 10, 0)
								[
									SNew(SBox).Visibility_Lambda([this] { return ShowName() ? EVisibility::Collapsed : EVisibility::Visible; })
									[Button(TEXT("Save and continue"), [this] { Save(); }, Accent)]
								]
								+SHorizontalBox::Slot().AutoWidth().Padding(0, 20, 0, 0)
									[Button(TEXT("Discard changes"), [this] { Proceed(); }, Warning)]
							]
							+SVerticalBox::Slot().AutoHeight().Padding(0, 14, 0, 8)
							[
								SNew(SHorizontalBox).Visibility_Lambda([this] { return ShowFiles(); })
								+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Label(TEXT("SAVED EVENTS"), 10, Accent, true)]
								+SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)
								[SNew(SBox).Visibility(Action==ETSAVProjectAction::Browse && FPaths::FileExists(UTSAVProjectSubsystem::LightingPracticePath()) ? EVisibility::Visible : EVisibility::Collapsed)
									[Button(TEXT("Try lighting show"), [this]{Choose(UTSAVProjectSubsystem::LightingPracticePath(),false);}, Accent)]]
								+SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)[Button(TEXT("Show folder"), [this] { ShowFolder(); })]
								+SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Refresh"), [this] { Refresh(); })]
							]
							+SVerticalBox::Slot().FillHeight(1)
							[
								SNew(SBox).HeightOverride(265).Visibility_Lambda([this] { return ShowFiles(); })
								[SAssignNew(Rows, SScrollBox).ConsumeMouseWheel(EConsumeMouseWheel::Always)]
							]
							+SVerticalBox::Slot().AutoHeight().Padding(0, 12, 0, 0)
							[
								SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(Hint).Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 10))
									.Visibility_Lambda([this] { return ShowFiles(); }).Text(FText::FromString(Directory))
							]
						]
					]
				]]
			];
			if (!bProtect) Refresh();
		}

		void RequestQuit()
		{
			// A browser is already open, so use this same modal to protect changes.
			// Never continue a pending open/new action when the user chose to exit.
			if (!Player.IsValid() || !Project.IsValid() || Action == ETSAVProjectAction::Quit) return;
			if (!Project->IsDirty())
			{
				StartOrQuit(Player.Get(), ETSAVProjectAction::Quit, Project.Get());
				return;
			}
			Action = ETSAVProjectAction::Quit;
			bProtect = true;
			bReplace = false;
			PendingPath.Reset();
			Message.Reset();
			OnComplete = OnCancel;
		}

	private:
		EVisibility ShowFiles() const { return bProtect ? EVisibility::Collapsed : EVisibility::Visible; }
		bool ShowName() const { return bProtect ? Project.IsValid() && Project->GetCurrentProjectPath().IsEmpty() : Action != ETSAVProjectAction::Browse; }
		FString Title() const
		{
			if (bProtect) return TEXT("Save your changes?");
			return Action == ETSAVProjectAction::Browse ? TEXT("Open an event") : TEXT("Save your event");
		}
		FString Explanation() const
		{
			if (bProtect && Project.IsValid())
			{
				const FString Next = Action == ETSAVProjectAction::Quit ? TEXT("exit")
					: Action == ETSAVProjectAction::New ? TEXT("start a blank event") : TEXT("open ") + FPaths::GetBaseFilename(PendingPath);
				return FString::Printf(TEXT("You have unsaved changes in %s. Save your work before you %s, or discard these changes."), *Project->GetProjectName(), *Next);
			}
			if (Action == ETSAVProjectAction::Browse)
				return TEXT("Open a saved event or recover its previous save as a separate copy. To import an event, copy its .tsav file into this folder and refresh.");
			return TEXT("Give this event a name, or select an existing name below. Replacing a file requires confirmation and keeps its previous save.");
		}

		void ShowFolder()
		{
			IFileManager& Files = IFileManager::Get();
			if (!Files.DirectoryExists(*Directory) && !Files.MakeDirectory(*Directory, true))
			{
				Message = TEXT("Could not create the events folder. Check your folder permissions.");
				return;
			}
			FPlatformProcess::ExploreFolder(*Directory);
		}

		void Refresh()
		{
			Rows->ClearChildren();
			TArray<FString> Paths;
			IFileManager& Files = IFileManager::Get();
			Files.FindFiles(Paths, *FPaths::Combine(Directory, TEXT("*.tsav")), true, false);
			TArray<FFile> Items;
			for (const FString& FileName : Paths)
			{
				const FString Path = FPaths::Combine(Directory, FileName);
				Items.Add(FFile{Path, Files.GetTimeStamp(*Path), Files.FileExists(*(Path + TEXT(".bak")))});
			}
			if(Action==ETSAVProjectAction::Browse)
			{
				Paths.Reset();
				const FString Recovery=Directory/TEXT("Recovery");
				Files.FindFiles(Paths,*(Recovery/TEXT("*.draft")),true,false);
				for (const FString& FileName:Paths)
				{
					const FString Path=Recovery/FileName;
					if(Project.IsValid() && Path!=Project->DraftPath())Items.Add(FFile{Path,Files.GetTimeStamp(*Path),false,true});
				}
			}
			Items.Sort([](const FFile& A, const FFile& B)
			{
				return A.Modified == B.Modified ? A.Path < B.Path : A.Modified > B.Modified;
			});
			if (Items.IsEmpty())
			{
				Rows->AddSlot()[SNew(SBorder).BorderImage(Brush()).BorderBackgroundColor(Card).Padding(18)
					[Label(TEXT("No saved events yet. Use Save or Ctrl+S to keep a project here."), 11, Hint)]];
			}
			for (const FFile& Item : Items)
			{
				const FString Base=FPaths::GetBaseFilename(Item.Path);
				const FString DisplayName=Item.bDraft?TEXT("Recovery  /  ")+Base.LeftChop(FMath::Min(33,Base.Len())):Base;
				const FString Time = Item.Modified.ToString(TEXT("%Y-%m-%d   %H:%M UTC")) + (Item.bDraft?TEXT("   /   Unsaved copy. All show outputs will lock."):TEXT(""));
				Rows->AddSlot().Padding(0, 0, 0, 4)
				[
					SNew(SBorder).BorderImage(Brush()).BorderBackgroundColor(Card).Padding(12, 9)
					[
						SNew(SHorizontalBox)
						+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(0, 0, 12, 0)
						[
							SNew(SVerticalBox)
							+SVerticalBox::Slot().AutoHeight()
							[
								SNew(STextBlock).ColorAndOpacity(Ink).Font(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 12))
									.Text(FText::FromString(DisplayName)).ToolTipText(FText::FromString(Item.Path)).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
							]
							+SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 0)[Label(Time, 10, Hint)]
						]
						+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 8, 0)
						[
							SNew(SBox).Visibility(Item.bHasBackup && Action == ETSAVProjectAction::Browse ? EVisibility::Visible : EVisibility::Collapsed)
								[Button(TEXT("Previous save"), [this, Path = Item.Path] { Choose(Path, true); })]
						]
						+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
							[
								Action == ETSAVProjectAction::Browse
								? Button(Item.bDraft?TEXT("Recover draft"):TEXT("Open"), [this, Path = Item.Path] { Choose(Path, false); }, Accent)
								: Button(TEXT("Use name"), [this, DisplayName] { NameInput->SetText(FText::FromString(DisplayName)); })
							]
					]
				];
			}
		}

		void Choose(const FString& Path, bool bBackup)
		{
			PendingPath = Path;
			bRecover = bBackup;
			Message.Reset();
			bReplace = false;
			if (Project.IsValid() && Project->IsDirty()) bProtect = true;
			else Proceed();
		}

		void Save()
		{
			if (!Project.IsValid()) return;
			FString Target = Project->GetCurrentProjectPath();
			FString CleanName = Name.TrimStartAndEnd();
			CleanName.RemoveFromEnd(TEXT(".tsav"), ESearchCase::IgnoreCase);
			if (ShowName())
			{
				if (!UTSAVProjectSubsystem::IsProjectNameValid(CleanName, Message)) return;
				Target = FPaths::Combine(Directory, CleanName + TEXT(".tsav"));
				if (!bReplace && IFileManager::Get().FileExists(*Target))
				{
					bReplace = true;
					Message = TEXT("This event already exists. Choose another name to keep both, or confirm replacement.");
					return;
				}
			}
			if (bProtect && !PendingPath.IsEmpty() && FPaths::IsSamePath(Target, PendingPath))
			{
				Message = TEXT("Saving here changes the version you chose. Cancel and use Save As to keep your edits in a separate file.");
				return;
			}
			if (!(ShowName() ? Project->SaveNamedProject(CleanName) : Project->SaveProject()))
			{
				Message = TEXT("Could not save. Check folder permissions, free space and the file name. Your edits are still open.");
				return;
			}
			if (bProtect) Proceed();
			else OnComplete.ExecuteIfBound();
		}

		void Proceed()
		{
			if (!Project.IsValid() || !Player.IsValid()) return;
			if (Action == ETSAVProjectAction::New || Action == ETSAVProjectAction::Quit)
			{
				StartOrQuit(Player.Get(), Action, Project.Get());
			}
			else
			{
				const bool bExample=!bRecover && FPaths::IsSamePath(PendingPath,UTSAVProjectSubsystem::LightingPracticePath());
				if (!(PendingPath.EndsWith(TEXT(".draft")) ? Project->OpenDraft(PendingPath) : bExample ? Project->OpenLightingPractice() : bRecover ? Project->RecoverProject(PendingPath) : Project->LoadProject(PendingPath)))
				{
					bProtect = false;
					bReplace = false;
					Message = Project->GetLoadProblem().IsEmpty() ? TEXT("This event is unreadable or incompatible") : Project->GetLoadProblem();
					Message += TEXT(". The current scene is intact. Try the previous save or another file.");
					return;
				}
				if (auto* Controller = Cast<ATSAVPlayerController>(Player.Get())) Controller->ViewAngle();
			}
			OnComplete.ExecuteIfBound();
		}

		TWeakObjectPtr<APlayerController> Player;
		TWeakObjectPtr<UTSAVProjectSubsystem> Project;
		TSharedPtr<SScrollBox> Rows;
		TSharedPtr<SEditableTextBox> NameInput;
		FSimpleDelegate OnCancel, OnComplete;
		ETSAVProjectAction Action = ETSAVProjectAction::Browse;
		FString Name, Directory, Message, PendingPath;
		bool bProtect = false, bRecover = false, bReplace = false;
	};
}

bool UTSAVProjectBrowserWidget::IsOpen(const APlayerController* Player)
{
	for (const auto& Browser : TSAVProjects::Browsers)
		if (Browser.IsValid() && Browser->GetOwningPlayer() == Player && Browser->IsInViewport()) return true;
	return false;
}

void UTSAVProjectBrowserWidget::Open(APlayerController* Player, ETSAVProjectAction Action, FSimpleDelegate OnComplete)
{
	if (!Player || !Player->GetGameInstance() || IsOpen(Player)) return;
	auto* Project = Player->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
	if (!Project) return;
	if (Action == ETSAVProjectAction::Save)
	{
		if (Project->GetCurrentProjectPath().IsEmpty()) Action = ETSAVProjectAction::SaveAs;
		else if (Project->SaveProject())
		{
			ShowReceipt(Player, TEXT("Saved   /   ") + Project->GetProjectName());
			OnComplete.ExecuteIfBound();
			return;
		}
	}
	if ((Action == ETSAVProjectAction::New || Action == ETSAVProjectAction::Quit) && !Project->IsDirty())
	{
		TSAVProjects::StartOrQuit(Player, Action, Project);
		OnComplete.ExecuteIfBound();
		return;
	}
	if (auto* Browser = CreateWidget<UTSAVProjectBrowserWidget>(Player))
	{
		TSAVProjects::Browsers.RemoveAll([](const auto& Entry) { return !Entry.IsValid() || !Entry->IsInViewport(); });
		TSAVProjects::Browsers.Add(Browser);
		Browser->InitialAction = Action;
		Browser->OnFinished = MoveTemp(OnComplete);
		Browser->SetIsFocusable(true);
		Browser->AddToViewport(900);
		Browser->SetKeyboardFocus();
	}
}

void UTSAVProjectBrowserWidget::ShowReceipt(APlayerController* Player, const FString& Message)
{
	if (auto* Toast = CreateWidget<UTSAVProjectBrowserWidget>(Player))
	{
		Toast->Receipt = Message;
		Toast->SetVisibility(ESlateVisibility::HitTestInvisible);
		Toast->AddToViewport(899);
		FTimerHandle Handle;
		Player->GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(Toast, [Toast] { Toast->RemoveFromParent(); }), 2.3f, false);
	}
}

TSharedRef<SWidget> UTSAVProjectBrowserWidget::RebuildWidget()
{
	if (!Receipt.IsEmpty())
	{
		return SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(FMargin(0, 0, 0, 54))
		[SNew(SBorder).BorderImage(TSAVProjects::Brush()).BorderBackgroundColor(TSAVProjects::Background)
			.Padding(20, 12)[TSAVProjects::Label(Receipt, 12, TSAVProjects::Accent, true)]];
	}
	if (!GetOwningPlayer()) return SNullWidget::NullWidget;
	auto Dialog = SNew(TSAVProjects::SProjectBrowser).Player(GetOwningPlayer()).Action(InitialAction)
		.OnCancel(FSimpleDelegate::CreateWeakLambda(this, [this] { RemoveFromParent(); }))
		.OnComplete(FSimpleDelegate::CreateWeakLambda(this, [this]
		{
			APlayerController* Player = GetOwningPlayer();
			if (Player && InitialAction != ETSAVProjectAction::Quit && InitialAction != ETSAVProjectAction::New)
			{
				const auto* Project = Player->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
				const FString Prefix = Project->IsDirty() ? TEXT("Unsaved copy   /   ") :
					InitialAction == ETSAVProjectAction::Browse ? TEXT("Opened   /   ") : TEXT("Saved   /   ");
				ShowReceipt(Player, Prefix + Project->GetProjectName());
			}
			RemoveFromParent();
			OnFinished.ExecuteIfBound();
		}));
	return TSAVWindow::WithTitleBar(GetWorld() ? GetWorld()->GetGameViewport() : nullptr,
		FSimpleDelegate::CreateSP(Dialog, &TSAVProjects::SProjectBrowser::RequestQuit), Dialog);
}

FReply UTSAVProjectBrowserWidget::NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (InKeyEvent.GetKey() == EKeys::Escape)
	{
		RemoveFromParent();
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
}
