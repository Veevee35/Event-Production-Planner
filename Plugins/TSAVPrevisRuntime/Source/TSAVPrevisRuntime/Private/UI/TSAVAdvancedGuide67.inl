// Copyright TSAV. All Rights Reserved.
// Methods of SEventSetup. Mark the same controls that write the event recipe.
// The walkthrough never reconstructs a form or replaces an existing project.
public:
		enum EGuide
		{
			GStart, GFormat, GGuests, GSeats, GVenue, GInclude, GStage, GDrape, GWall,
			GSound, GSides, GCameras, GLights, GPerimeter, GTruss, GDesk, GPeople, GFinish, GCount
		};
		struct FMarker { int32 Tab; const TCHAR* Heading; const TCHAR* Text; const TCHAR* Metric=nullptr; };
		static const FMarker& Marker(int32 N)
		{
			static const FMarker Map[]={
				{0,TEXT("Open Advanced start"),TEXT("Select Advanced start above. You'll set up a 500-person corporate show using the real department tabs. Amber marks the controls to use.")},
				{0,TEXT("Choose the event layout"),TEXT("Choose Conference, then Theater. This puts chairs in rows facing the stage and adds a lectern with a microphone for the host.")},
				{0,TEXT("Invite 500 guests"),TEXT("Name the event if you like. Replace 120 with 500 in Guests. The floor plan updates as you type.")},
				{0,TEXT("Break up the rows"),TEXT("Leave the clear-floor option off. Check Customize seating blocks. Set Max per row in a block to 10, Rows per block to 10 and Aisle width to 5 ft."),TEXT("Leave the clear-floor option off. Check Customize seating blocks. Set Max per row in a block to 10, Rows per block to 10 and Aisle width to 1.524 m.")},
				{0,TEXT("Let the venue fit the seats"),TEXT("Leave Venue width and Venue depth blank for Auto. Keep Outdoor off. The plan sizes the room around the seats and production equipment.")},
				{0,TEXT("Choose the departments"),TEXT("Keep Stage lighting, Side screens and Audio checked. Leave the LED backdrop off for now. You'll add it after sizing the stage.")},
				{5,TEXT("Size the stage"),TEXT("Enter 40 for Stage width and 20 for Stage depth. Leave Height at 0 for Auto. This leaves room to walk around the backdrop to the microphone."),TEXT("Enter 12.192 for Stage width and 6.096 for Stage depth. Leave Height at 0 for Auto. This leaves room for the host's entrance.")},
				{8,TEXT("Mask the backstage area"),TEXT("Check Include in event to hang the drape behind the stage. Keep the default width so the fabric follows the deck.")},
				{9,TEXT("Add the center wall"),TEXT("Check Include in event. Choose On stage and Aux 1. Use 16 columns, 8 rows, 19.685 in cabinet width and 3.48 ft back edge inset for the host."),TEXT("Check Include in event. Choose On stage and Aux 1. Use 16 columns, 8 rows, 500 mm cabinet width and 1.06 m back edge inset for the host.")},
				{1,TEXT("Choose the speaker system"),TEXT("Keep Include in event checked. Choose a speaker set or keep the suggested array. Per side counts boxes in each hang. The walk-on track plays from the timeline.")},
				{2,TEXT("Show the speaker to both sides"),TEXT("Keep Side screens included. Choose LED and Both sides. These screens will follow Program, the live picture selected in the switcher.")},
				{2,TEXT("Set up two camera shots"),TEXT("Enter 2 for Camera positions. Leave the automatic positions in the map. Camera 1 follows the entrance with a wide shot. Camera 2 frames the lectern.")},
				{3,TEXT("Light the stage"),TEXT("Set Front lights to 7 and Back lights to 6. Keep the suggested fixture models. The front row lights the host and the rear row adds color.")},
				{3,TEXT("Add the room color"),TEXT("Check Room perimeter uplights and set Total to 16. The floor fixtures will have a part in the walk-on effect.")},
				{6,TEXT("Confirm the lighting support"),TEXT("Keep Global Truss F34 included for the front and back lights. Leave the standard configuration for this rehearsal. Check real rigging separately.")},
				{4,TEXT("Place the control desk"),TEXT("FOH means front of house, where the crew runs the show. Set Mix position to Rear center. Look for the desk at the back of the plan.")},
				{4,TEXT("Fill the seats"),TEXT("Check Show seated guests under Sightlines. This puts people in the 500 chairs to help you judge what the audience will see.")},
				{0,TEXT("Build your event"),TEXT("Check the room summary below, then click Build event. Private rehearsal locks external outputs. You'll continue in the real show controls.")}
			};
			static_assert(UE_ARRAY_COUNT(Map)==GCount);
			return Map[N];
		}
		int32 Step=INDEX_NONE;
		FSimpleDelegate ContinueTour;
		TWeakPtr<SWidget> Targets[GCount];
		TWeakPtr<SButton> AdvancedButton;
		TSharedPtr<SButton> BuildButton;
		bool Guided() const { return Step!=INDEX_NONE; }
		bool At(int32 N) const { return Step==N && Marker(N).Tab==Page; }

		void BeginGuide()
		{
			Step=GStart;
			Session=Owner->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>()->PlanSession;
			ContinueTour=PendingGuide;
			TSAVOpening66::Defaults(Options);
			// Start the hands-on fields at their typical builder values. Skip fills
			// one step from the opening recipe. Back keeps completed edits.
			Options.bAdvanced=Options.bDrape=Options.bSeatedGuests=false;
			Options.Guests=120;
			Options.StageWidthCm=Options.StageDepthCm=0;
			Options.Seating.bCustom=false;
			Options.Video.Cameras=1;
			Options.Backdrop.bEnabled=false;
			Options.Rig.Front=Options.Rig.Rear=4;
			Options.Rig.bPerimeter=false;
		}
		TSharedRef<SWidget> Spotlight(EGuide N,TSharedRef<SWidget> Content)
		{
			if (!Guided()) return Content;
			auto Frame=SNew(SBorder).BorderImage(Fill()).Padding(2.5f)
				.BorderBackgroundColor_Lambda([this,N]{return At(N) ? TSAVDialog::WarmAccent : FLinearColor::Transparent;})
				[SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(Ink).Padding(3)[Content]];
			if (!Targets[N].IsValid()) Targets[N]=Frame;
			return Frame;
		}
		bool Done(int32 N) const
		{
			const auto& O=Options;
			switch(N)
			{
			case GStart: return O.bAdvanced;
			case GFormat: return O.Preset==ETSAVEventPreset::Conference && O.Format==0;
			case GGuests: return O.Guests==500;
			case GSeats: return !O.Seating.bManual && O.Seating.bCustom && O.Seating.MaxAcross==10 &&
				O.Seating.RowsPerBlock==10 && FMath::IsNearlyEqual(O.Seating.AisleWidthCm,152.4f,.05f);
			case GVenue: return O.RoomImport.Empty() && Read(2).IsEmpty() && Read(3).IsEmpty() && !O.bOutdoor;
			case GInclude: return O.bLighting && O.bVideo && O.bAudio;
			case GStage: return O.StageImport.Empty() && FMath::IsNearlyEqual(O.StageWidthCm,1219.2f,1.f) &&
				FMath::IsNearlyEqual(O.StageDepthCm,609.6f,1.f) && FMath::IsNearlyZero(O.DeckHeightCm);
			case GDrape: return O.bDrape;
			case GWall: return O.Backdrop.bEnabled && O.Backdrop.OnDeck() && O.Backdrop.Output==TEXT("Aux 1") &&
				BackdropColumns==16 && BackdropRows==8 && FMath::IsNearlyEqual(O.Backdrop.SetbackCm,106.f,1.f) &&
				FMath::IsNearlyEqual(O.Backdrop.PanelWidthCm,50.f,.1f);
			case GSound: return O.bAudio;
			case GSides: return O.bVideo && !O.Video.bProjection && O.Video.Placement==ETSAVWallPlacement::Both;
			case GCameras: return O.Video.Cameras==2 && O.Video.FeedCount()==2;
			case GLights: return O.bLighting && O.Rig.Front==7 && O.Rig.Rear==6;
			case GPerimeter: return O.Rig.bPerimeter && O.Rig.UplightCount==16;
			case GTruss: return O.bLighting;
			case GDesk: return O.Desk==ETSAVDeskPosition::Center;
			case GPeople: return O.bSeatedGuests;
			case GFinish: return bValid;
			default: return false;
			}
		}

		void UseExample()
		{
			TGuardValue<bool> Guard(bConverting,true);
			FTSAVEventOptions Example;
			TSAVOpening66::Defaults(Example);
			auto& O=Options;
			auto Sync=[this](const void* Target)
			{
				for (const auto& E:Numbers) if (E.Target==Target) E.RefreshDisplay();
			};
			switch (Step)
			{
			case GStart: O.bAdvanced=true; break;
			case GFormat: O.Preset=Example.Preset; O.Format=Example.Format; break;
			case GGuests:
				if (FString Why; !Read(0).IsEmpty() && !UTSAVProjectSubsystem::IsProjectNameValid(Read(0),Why))
					Fields[0]->SetText(FText::GetEmpty());
				Fields[1]->SetText(FText::FromString(FString::FromInt(Example.Guests))); break;
			case GSeats:
				O.Seating=Example.Seating;
				for (const auto& E:Numbers) if (E.Tab==0) E.RefreshDisplay();
				break;
			case GVenue:
				O.bOutdoor=false;
				Fields[2]->SetText(FText::GetEmpty()); Fields[3]->SetText(FText::GetEmpty());
				break;
			case GInclude: O.bLighting=O.bVideo=O.bAudio=true; break;
			case GStage:
				Fields[4]->SetText(FText::FromString(TSAVUnits::Number(Example.StageWidthCm/Factor(),6)));
				Fields[5]->SetText(FText::FromString(TSAVUnits::Number(Example.StageDepthCm/Factor(),6)));
				O.DeckHeightCm=0; Sync(&O.DeckHeightCm);
				break;
			case GDrape: O.bDrape=true; break;
			case GWall:
				O.Backdrop=Example.Backdrop;
				CurveMode=0; bShowBackdropRig=false; bHasCustomShape=false;
				LoadBackdropFields();
				break;
			case GSound: O.bAudio=true; break;
			case GSides:
				O.bVideo=true; O.Video.bProjection=false; O.Video.Placement=ETSAVWallPlacement::Both;
				break;
			case GCameras:
				O.Video.Cameras=Example.Video.Cameras;
				O.Video.PTZHeads.Reset(); Sync(&O.Video.Cameras);
				break;
			case GLights:
				O.bLighting=true; O.Rig.Front=Example.Rig.Front; O.Rig.Rear=Example.Rig.Rear;
				Sync(&O.Rig.Front); Sync(&O.Rig.Rear);
				break;
			case GPerimeter:
				O.Rig.bPerimeter=true;
				O.Rig.UplightCount=Example.Rig.UplightCount; Sync(&O.Rig.UplightCount);
				break;
			case GTruss: O.bLighting=true; break;
			case GDesk: O.Desk=ETSAVDeskPosition::Center; break;
			case GPeople: O.bSeatedGuests=true; break;
			default: break;
			}
		}
		void Visit(int32 N)
		{
			Step=FMath::Clamp(N,0,int32(GFinish));
			SelectPage(Marker(Step).Tab);
			if (Step>GStart && Step<GFinish)
				if (auto Focus=Targets[Step].Pin())
					Body->ScrollDescendantIntoView(Focus,false,EDescendantScrollDestination::Center,12.f);
		}
		void NextGuide(bool bSkip)
		{
			if (!Guided()) return;
			if (Page!=Marker(Step).Tab) { Visit(Step); return; }
			if (Step==GFinish) { Build(); return; }
			if (bSkip) UseExample();
			Refresh();
			if (!Done(Step))
			{
				Visit(Step);
				if (bValid) Feedback(TEXT("Check the highlighted settings or choose Skip to use the example."),true);
				return;
			}
			if (!bValid) return;
			Visit(Step+1);
		}
		void ChooseTab(int32 Index)
		{
			if (Guided())
			{
				if (Marker(Step).Tab==Index) { Visit(Step); return; }
				if (Step<GFinish && Marker(Step+1).Tab==Index && Done(Step) && bValid)
				{ Visit(Step+1); return; }
			}
			SelectPage(Index);
		}
		void ChooseMode(bool bAdvanced)
		{
			Options.bAdvanced=bAdvanced;
			if (!Guided()) SelectPage(0);
			else if (!bAdvanced) Visit(GStart);
			else Visit(Step==GStart ? int32(GFormat) : Step);
		}
		TSharedRef<SWidget> TutorialCard()
		{
			if (!Guided()) return SNullWidget::NullWidget;
			auto Command=[this](int Move)
			{
				return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).HAlign(HAlign_Center).ContentPadding(FMargin(6,8))
					.ButtonColorAndOpacity(Move>0?TSAVDialog::Action:TSAVDialog::Surface)
					.IsEnabled_Lambda([this,Move]{return Guided() && (Move<0 ? Step>0 : Step<GFinish || Page!=Marker(Step).Tab);})
					.OnClicked_Lambda([this,Move]{
						if (Move<0) Visit(Step-1);
						else NextGuide(Move==0);
						return FReply::Handled();
					})
					[SNew(STextBlock).Font(Font(11,true)).ColorAndOpacity(FLinearColor::White).Text_Lambda([this,Move]{
						return FText::FromString(Move<0 ? TEXT("Back") : Move==0 ? TEXT("Skip") :
							Guided() && Marker(Step).Tab!=Page ? TEXT("Return") : TEXT("Next"));
					})];
			};
			return SNew(SBox).Visibility_Lambda([this]{ return Guided() ? EVisibility::Visible : EVisibility::Collapsed; })
			[SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
						[SNew(STextBlock).Font(Font(10,true)).ColorAndOpacity(TSAVDialog::WarmAccent).Text_Lambda([this]{
							return Guided() ? FText::FromString(FString::Printf(TEXT("FIRST EVENT    %02d / %02d    %s"),Step+1,int32(GCount),Pages[Marker(Step).Tab])) : FText::GetEmpty();
						})]
					+SHorizontalBox::Slot().AutoWidth()[Action(TEXT("Leave guide"),[this]{Step=INDEX_NONE; ContinueTour.Unbind(); Refresh();})]]
				+SVerticalBox::Slot().AutoHeight().Padding(0,7,0,5)
					[SNew(STextBlock).Font(Font(15,true)).ColorAndOpacity(FLinearColor::White).WrapTextAt(342.f)
						.Text_Lambda([this]{ return Guided()?FText::FromString(Marker(Step).Heading):FText::GetEmpty();})]
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,7)
					[SNew(STextBlock).Font(Font(11)).ColorAndOpacity(TSAVDialog::Label).WrapTextAt(344.f)
						.Text_Lambda([this]{
							if (!Guided()) return FText::GetEmpty();
							const auto& M=Marker(Step);
							if (M.Tab!=Page) return FText::FromString(FString::Printf(TEXT("Explore this page, then choose %s or Return to resume the highlighted step."),Pages[M.Tab]));
							return FText::FromString(!TSAVUnits::Feet() && M.Metric ? M.Metric : M.Text);
						})]
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,9)
					[SNew(STextBlock).Font(Font(10,true)).ColorAndOpacity_Lambda([this]{
						return FSlateColor(Guided() && bValid && Done(Step) ? Turquoise : Muted);
					}).Text_Lambda([this]{
						if (!Guided()) return FText::GetEmpty();
						return FText::FromString(Step==GFinish ? TEXT("Build event opens your room in 3D.") :
							bValid && Done(Step) ? TEXT("Settings match. Choose Next.") : TEXT("Skip fills in the example for this step."));
					})]
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,14)[Line({Command(-1),Command(0),Command(1)})]
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)[SNew(SBox).HeightOverride(1)[SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(TSAVDialog::EdgeColor).Padding(0)]]
			];
		}

#if !UE_BUILD_SHIPPING
		bool Exercise(int32 Phase,FString& Error)
		{
			auto Fail=[&](const TCHAR* Reason){
				Error=FString::Printf(TEXT("Advanced %d / %s / %s"),Step,Reason,*Status->GetText().ToString());
				return false;
			};
			auto Write=[this](const void* Target,const TCHAR* Value){
				for(const auto& E:Numbers) if(E.Target==Target) E.Edit->SetText(FText::FromString(Value));
			};
			auto Advance=[&](int32 Last){
				while (Step<Last)
				{
					const int32 From=Step;
					if (!Targets[Step].IsValid()) return Fail(TEXT("Missing highlight"));
					bool bSkip=false;
					switch (Step)
					{
					case GStage: break;
					case GWall:
						Options.Backdrop.bEnabled=true;
						Write(&Options.Backdrop.SetbackCm,TSAVUnits::Feet()?TEXT("3.48"):TEXT("1.06"));
						Write(&Options.Backdrop.PanelWidthCm,TSAVUnits::Feet()?TEXT("19.685"):TEXT("500"));
						break;
					case GCameras: Write(&Options.Video.Cameras,TEXT("2")); break;
					case GLights:
						Write(&Options.Rig.Front,TEXT("7")); Write(&Options.Rig.Rear,TEXT("6"));
						break;
					default: bSkip=true; break;
					}
					NextGuide(bSkip);
					if (Step!=From+1) return Fail(TEXT("Cannot advance"));
				}
				return true;
			};
			switch (Phase)
			{
			case 0: return (At(GStart) && !Options.bAdvanced && AdvancedButton.IsValid()) || Fail(TEXT("Advanced start"));
			case 1:
				if (!At(GStart) || !AdvancedButton.IsValid()) return Fail(TEXT("Start"));
				AdvancedButton.Pin()->SimulateClick();
				if (!At(GFormat) || !Advance(GGuests)) return Fail(TEXT("Layout"));
				NextGuide(false);
				if (!At(GGuests)) return Fail(TEXT("Guest check skipped"));
				Fields[1]->SetText(FText::FromString(TEXT("500")));
				NextGuide(false);
				if (!At(GSeats)) return Fail(TEXT("Guest input"));
				Visit(Step-1);
				return (At(GGuests) && Done(GGuests)) || Fail(TEXT("Back lost edit"));
			case 2:
				if (!Advance(GStage)) return false;
				Fields[4]->SetText(FText::FromString(TSAVUnits::Feet()?TEXT("40"):TEXT("12.192")));
				Fields[5]->SetText(FText::FromString(TSAVUnits::Feet()?TEXT("20"):TEXT("6.096")));
				Refresh();
				return (At(GStage) && Done(GStage)) || Fail(TEXT("Stage"));
			case 3:
				if (!Advance(GFinish)) return false;
				return (At(GFinish) && bValid && BuildButton.IsValid()) || Fail(TEXT("Review"));
			case 4:
				if (!At(GFinish) || !BuildButton.IsValid()) return Fail(TEXT("Build"));
				BuildButton->SimulateClick();
				return (!Owner.IsValid() || !Owner->IsInViewport()) || Fail(TEXT("Project creation"));
			default: return Fail(TEXT("Unknown test"));
			}
		}
#endif
