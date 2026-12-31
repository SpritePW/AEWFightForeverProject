#include "SEntranceMaker.h"
#include "SEntrancePreview.h"
#include "EntranceMakerSettings.h"
#include "AEWDelete.h"
#include "AEWMadeList.h"
#include "AEWToolUI.h"

#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "AssetData.h"
#include "AssetThumbnail.h"
#include "DesktopPlatformModule.h"
#include "Editor.h"
#include "Engine/DataTable.h"
#include "Engine/SkeletalMesh.h"
#include "Framework/Application/SlateApplication.h"
#include "IDesktopPlatform.h"
#include "LevelSequence.h"
#include "Misc/Paths.h"
#include "PropertyCustomizationHelpers.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "AEWEntranceMaker"

void SEntranceMaker::Construct(const FArguments& InArgs)
{
	ThumbnailPool = MakeShareable(new FAssetThumbnailPool(8));

	FToolWindow Window;
	Window.Files = {
		AEWToolUI::MakeButton(LOCTEXT("New", "New"), LOCTEXT("NewTip", "Start another entrance."), [this]() { StartNew(); }),
		AEWToolUI::MakeAssetButton(LOCTEXT("Edit", "Edit..."), LOCTEXT("EditTip", "Pick an entrance you made."), { TEXT("LevelSequence") },
			[this](const FAssetData& Asset) { return !EntranceMaker::FindEntrance(Tables, Asset.PackageName).IsNone(); },
			[this](const FAssetData& Asset) { EditAsset(Asset); }) };
	Window.Actions = {
		AEWToolUI::MakeOrSaveButton(LOCTEXT("Make", "Make entrance"), [this]() { return Request.bEditing; },
			[this]() { return Tables.IsUsable() && (Request.bEditing || !Request.FbxFile.IsEmpty()); }, [this]() { DoMake(); }),
		AEWToolUI::ShowIf([this]() { return Request.bEditing; },
			AEWToolUI::MakeDangerButton(LOCTEXT("DeleteEntrance", "Delete..."), LOCTEXT("DeleteEntranceTip", "Delete this entrance with its rows, unlock and assets."),
				[this]() { DeleteEntrance(); })) };
	Window.Maintenance = {
		AEWToolUI::MakeButton(LOCTEXT("Reload", "Reload tables"), LOCTEXT("ReloadTip", "Read the tables again."), [this]() { ReloadTables(); }) };
	Window.Status = TAttribute<FText>::Create(TAttribute<FText>::FGetter::CreateSP(this, &SEntranceMaker::GetStatusText));
	SAssignNew(Preview, SEntrancePreview, &Request);
	Window.List = SNew(SSplitter)
		.Orientation(Orient_Vertical)
		+ SSplitter::Slot().Value(0.75f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().FillHeight(1.f).HAlign(HAlign_Fill)
			[
				SNew(SBox)
				.MinAspectRatio(16.f / 9.f)
				.MaxAspectRatio(16.f / 9.f)
				[
					Preview.ToSharedRef()
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)
			[
				Preview->MakeTimeline()
			]
		]
		+ SSplitter::Slot().Value(0.25f)
		[
			SAssignNew(List, SMadeList)
			.Columns({ LOCTEXT("ColId", "ID"), LOCTEXT("ColName", "Name"), LOCTEXT("ColAsset", "Assets") })
			.OnPicked([this](const FString& Key) { EditRow(FName(*Key)); })
		];
	Window.Main = {
		AEWToolUI::MakeSection(LOCTEXT("EntranceSection", "Entrance"), AEWToolUI::MakeFields({
			AEWToolUI::MakeRow(LOCTEXT("Fbx", "FBX file"),
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 0, 4, 0)
				[
					AEWToolUI::MakeTextField(&Request.FbxFile)
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					AEWToolUI::MakeButton(LOCTEXT("Dots", "..."), LOCTEXT("DotsTip", "Pick the FBX exported by the Blender add-on."), [this]() { BrowseFbx(); })
				]),
			SNew(STextBlock)
				.AutoWrapText(true)
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.Text(this, &SEntranceMaker::GetSidecarText),
			AEWToolUI::MakeRow(LOCTEXT("Display", "Menu name"), AEWToolUI::MakeTextField(&Request.DisplayName),
				LOCTEXT("DisplayTip", "Name shown in the entrance menu.")),
			AEWToolUI::MakeRow(LOCTEXT("Short", "Asset name"),
				AEWToolUI::EnableIf([this]() { return !Request.bEditing; }, AEWToolUI::MakeTextField(&Request.ShortName)),
				LOCTEXT("ShortTip", "Letters and digits only.")) })),
		AEWToolUI::MakeSection(LOCTEXT("CameraSection", "Cameras and fades"), MakeCameras()) };
	Window.Advanced = AEWToolUI::MakeFields({
			AEWToolUI::MakeRow(LOCTEXT("Template", "Template"),
				SNew(SObjectPropertyEntryBox)
				.IsEnabled_Lambda([this]() { return !Request.bEditing; })
				.AllowedClass(ULevelSequence::StaticClass())
				.ObjectPath_Lambda([this]() { return Request.TemplateSequence; })
				.OnObjectChanged_Lambda([this](const FAssetData& Asset)
				{
					Request.TemplateSequence = Asset.IsValid() ? Asset.ObjectPath.ToString() : FString();
					UEntranceMakerSettings* Mutable = GetMutableDefault<UEntranceMakerSettings>();
					Mutable->TemplateSequence = FSoftObjectPath(Request.TemplateSequence);
					Mutable->UpdateDefaultConfigFile();
				})
				.ThumbnailPool(ThumbnailPool)
				.AllowClear(true),
				LOCTEXT("TemplateTip", "Sequence to copy. Empty = make cameras and fades.")),
			AEWToolUI::MakeRow(LOCTEXT("LocX", "Location X"), AEWToolUI::MakeFloat(&Request.Location.X), LOCTEXT("LocXTip", "Start X from the Blender add-on.")),
			AEWToolUI::MakeRow(LOCTEXT("LocY", "Location Y"), AEWToolUI::MakeFloat(&Request.Location.Y)),
			AEWToolUI::MakeRow(LOCTEXT("LocZ", "Location Z"), AEWToolUI::MakeFloat(&Request.Location.Z), LOCTEXT("LocZTip", "87 = feet on the stage.")),
			AEWToolUI::MakeRow(LOCTEXT("Yaw", "Yaw"), AEWToolUI::MakeFloat(&Request.Yaw), LOCTEXT("YawTip", "180 = facing the ring.")),
			AEWToolUI::MakeRow(LOCTEXT("EntranceId", "Entrance ID"),
				AEWToolUI::EnableIf([this]() { return !Request.bEditing; }, AEWToolUI::MakeIdField(&Request.EntranceID, [this]() { SuggestIds(true, false); })),
				LOCTEXT("EntranceIdTip", "Row in the entrance table.")),
			AEWToolUI::MakeRow(LOCTEXT("UnlockId", "Unlock ID"),
				AEWToolUI::EnableIf([this]() { return !Request.bEditing; }, AEWToolUI::MakeIdField(&Request.UnlockID, [this]() { SuggestIds(false, true); })),
				LOCTEXT("UnlockIdTip", "Each entrance needs its own.")) });
	Window.Packaging = AEWToolUI::MakePackagingSection(&Request.ChunkID, [this]()
	{
		return Request.ShortName.IsEmpty() || Request.EntranceID <= 0 ? FString()
			: EntranceMaker::FolderFor(Request) / (TEXT("PAL_") + EntranceMaker::AssetBase(Request));
	});
	Window.Settings = GetMutableDefault<UEntranceMakerSettings>();
	Window.Log = &LogText;
	ChildSlot[ AEWToolUI::MakeToolWindow(Window) ];

	GetMutableDefault<UEntranceMakerSettings>()->OnSettingChanged().AddSP(this, &SEntranceMaker::OnSettingsChanged);
	ReloadTables();
	StartNew();
	AddLog(TEXT("Pick the FBX, name the entrance, then Make entrance. To change one, click it in the list."));
}

void SEntranceMaker::AddLog(const FString& Line)
{
	if (!LogText.IsEmpty())
	{
		LogText += TEXT("\n");
	}
	LogText += Line;
	UE_LOG(LogAEWEntranceMaker, Log, TEXT("%s"), *Line);
}

void SEntranceMaker::ReloadTables()
{
	TArray<FString> Errors;
	Tables = EntranceMaker::LoadTables(Errors);
	for (const FString& E : Errors)
	{
		AddLog(TEXT("ERROR: ") + E);
	}
	if (Tables.IsUsable())
	{
		AddLog(FString::Printf(TEXT("Tables loaded: %s (%d rows), %s (%d rows)."),
			*Tables.Entrance->GetName(), Tables.Entrance->GetRowMap().Num(), *Tables.Unlock->GetName(), Tables.Unlock->GetRowMap().Num()));
	}
	RefreshList();
}

void SEntranceMaker::RefreshList()
{
	TArray<FMadeItem> Items;
	for (const FName Row : EntranceMaker::MadeEntrances(Tables))
	{
		FEntranceRequest Made;
		if (EntranceMaker::ReadEntrance(Tables, Row, Made))
		{
			Items.Add({ Row.ToString(), { Row.ToString(), Made.DisplayName, Made.ShortName } });
		}
	}
	List->SetItems(Items);
}

void SEntranceMaker::SuggestIds(bool bEntrance, bool bUnlock)
{
	if (!Tables.IsUsable())
	{
		return;
	}
	int32 EntranceID = 0;
	int32 UnlockID = 0;
	EntranceMaker::SuggestIds(Tables, EntranceID, UnlockID);
	if (bEntrance && EntranceID > 0) Request.EntranceID = EntranceID;
	if (bUnlock && UnlockID > 0) Request.UnlockID = UnlockID;
}

void SEntranceMaker::BrowseFbx()
{
	IDesktopPlatform* Desktop = FDesktopPlatformModule::Get();
	if (!Desktop)
	{
		return;
	}
	TArray<FString> Files;
	const void* Parent = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr);
	const FString Start = Request.FbxFile.IsEmpty() ? FString() : FPaths::GetPath(Request.FbxFile);
	if (Desktop->OpenFileDialog(Parent, TEXT("Pick the entrance FBX"), Start, FString(), TEXT("FBX animation (*.fbx)|*.fbx"), EFileDialogFlags::None, Files) && Files.Num() > 0)
	{
		SetFbx(Files[0]);
	}
}

void SEntranceMaker::SetFbx(const FString& File)
{
	Request.FbxFile = FPaths::ConvertRelativePathToFull(File);
	Sidecar = EntranceMaker::ReadSidecar(Request.FbxFile);
	FString Base = FPaths::GetBaseFilename(Request.FbxFile);
	if (Sidecar.bValid)
	{
		Request.Location = FVector(Sidecar.StartX, Sidecar.StartY, Sidecar.StartZ);
		Request.Yaw = Sidecar.Yaw;
		if (!Sidecar.Name.IsEmpty())
		{
			Base = Sidecar.Name;
		}
		AddLog(FString::Printf(TEXT("%s: Start X %.0f, %.1f s, %s"), *FPaths::GetCleanFilename(Request.FbxFile), Sidecar.StartX, Sidecar.Seconds, *Sidecar.Sections));
	}
	else
	{
		AddLog(TEXT("warning: no .json next to the FBX; set Location X (Advanced) to the Start X shown in the Blender add-on."));
	}
	if (Request.ShortName.IsEmpty())
	{
		FString Short = Base;
		Short.RemoveFromStart(TEXT("Ent_"));
		Request.ShortName = EntranceMaker::CleanShortName(Short);
	}
}

void SEntranceMaker::StartNew()
{
	const UEntranceMakerSettings* Settings = GetDefault<UEntranceMakerSettings>();
	Request = FEntranceRequest();
	Request.Location = Settings->DefaultLocation;
	Request.Yaw = Settings->DefaultYaw;
	Request.TemplateSequence = Settings->TemplateSequence.ToString();
	Request.Cameras.FadeIn = Settings->FadeOutSeconds;
	Request.Cameras.FadeOut = Settings->FadeOutSeconds;
	Preview->SetAnimation(nullptr);
	Sidecar = FEntranceSidecar();
	SuggestIds();
	List->Select(FString());
}

void SEntranceMaker::EditAsset(const FAssetData& Asset)
{
	const FName Row = EntranceMaker::FindEntrance(Tables, Asset.PackageName);
	if (Row.IsNone())
	{
		AddLog(FString::Printf(TEXT("%s isn't used by an entrance you made."), *Asset.AssetName.ToString()));
		return;
	}
	EditRow(Row);
}

void SEntranceMaker::EditRow(FName Row)
{
	StartNew();
	if (EntranceMaker::ReadEntrance(Tables, Row, Request))
	{
		List->Select(Row.ToString());
		AddLog(FString::Printf(TEXT("---- edit entrance %s \"%s\""), *Row.ToString(), *Request.DisplayName));
		ShowAssets(Row, true);
	}
}

void SEntranceMaker::DoMake()
{
	TArray<FString> Log;
	bool bOk = false;
	if (Request.bEditing && Request.FbxFile.IsEmpty())
	{
		AddLog(TEXT("---- save ") + Request.DisplayName);
		bOk = EntranceMaker::SaveFields(Tables, Request, Log);
	}
	else
	{
		AddLog(TEXT("---- make ") + Request.DisplayName);
		Preview->SetAnimation(nullptr);
		bOk = EntranceMaker::MakeEntrance(Tables, Request, Log);
		if (bOk)
		{
			Log.Add(TEXT("In game: pick the entrance in Create > Entrance (it is unlocked)."));
		}
	}
	for (const FString& Line : Log) AddLog(Line);
	if (Request.bEditing || bOk)
	{
		const float Time = Preview->GetTime();
		ShowAssets(FName(*FString::FromInt(Request.EntranceID)), bOk && !Request.Cameras.bKnown);
		Preview->SetTime(Time);
	}
	if (bOk)
	{
		Request.bOverwrite = true;
		Request.bEditing = true;
		Request.ChunkID = 0;
		Request.FbxFile.Reset();
		RefreshList();
		List->Select(FString::FromInt(Request.EntranceID));
	}
}

void SEntranceMaker::DeleteEntrance()
{
	TArray<FString> Log;
	FAEWDeletePlan Plan;
	const bool bPlanned = EntranceMaker::PlanDelete(Tables, FName(*FString::FromInt(Request.EntranceID)), Plan, Log);
	if (bPlanned && !AEWDelete::Ask(Plan))
	{
		return;
	}
	if (bPlanned)
	{
		AddLog(TEXT("---- delete ") + Plan.What);
		Preview->SetAnimation(nullptr);
		Log.Add(AEWDelete::Run(Plan, Log) ? TEXT("Done.") : TEXT("Failed - see the errors above."));
	}
	for (const FString& Line : Log) AddLog(Line);
	RefreshList();
	if (EntranceMaker::MadeEntrances(Tables).Contains(FName(*FString::FromInt(Request.EntranceID))))
	{
		List->Select(FString::FromInt(Request.EntranceID));
	}
	else
	{
		StartNew();
	}
}

void SEntranceMaker::OnSettingsChanged(UObject*, FPropertyChangedEvent&)
{
	ReloadTables();
	ShowModel();
}

void SEntranceMaker::ShowModel()
{
	const UEntranceMakerSettings* Settings = GetDefault<UEntranceMakerSettings>();
	FString Problem;
	Preview->SetModel(SAEWPreview::FindModel(Settings->PreviewModel, Settings->Skeleton, Problem));
	if (!Problem.IsEmpty())
	{
		AddLog(Problem);
	}
}

void SEntranceMaker::ShowAssets(FName Row, bool bReadCameras)
{
	UAnimSequence* Anim = nullptr;
	ULevelSequence* Sequence = nullptr;
	EntranceMaker::LoadAssets(Tables, Row, Anim, Sequence);
	if (bReadCameras)
	{
		FEntranceCameras Cameras;
		if (!EntranceCameras::Read(Sequence, Cameras))
		{
			Cameras.FadeIn = Request.Cameras.FadeIn;
			Cameras.FadeOut = Request.Cameras.FadeOut;
		}
		Request.Cameras = Cameras;
	}
	if (Anim)
	{
		ShowModel();
	}
	Preview->SetAnimation(Anim);
}

FEntranceShot* SEntranceMaker::CurrentShot()
{
	TArray<FEntranceShot>& Shots = Request.Cameras.Shots;
	return Shots.Num() > 0 && Preview->IsReady() ? &Shots[EntranceCameras::ShotAt(Shots, Preview->GetTime())] : nullptr;
}

void SEntranceMaker::CutHere()
{
	TArray<FEntranceShot>& Shots = Request.Cameras.Shots;
	const float Time = Preview->GetTime();
	const int32 Index = EntranceCameras::ShotAt(Shots, Time);
	if (!Shots.IsValidIndex(Index))
	{
		return;
	}
	const float Start = EntranceCameras::StartOf(Shots, Index);
	const float End = EntranceCameras::EndOf(Shots, Index, Preview->GetSeconds());
	if (Time - Start < 0.3f || End - Time < 0.3f)
	{
		AddLog(TEXT("Move the time further away from the next cut first."));
		return;
	}
	FEntranceShot Next = Shots[Index];
	if (Next.bMoves)
	{
		Next.From = EntranceCameras::ViewAt(Shots[Index], Start, End, Time);
		Shots[Index].To = Next.From;
	}
	if (!Next.bFollow)
	{
		const FVector Travelled = FRotator(0.f, Request.Yaw, 0.f).UnrotateVector(Preview->GetPath().At(Time, Request.Location, Request.Yaw) - Preview->GetPath().At(Start, Request.Location, Request.Yaw));
		Next.From.Position -= Travelled;
		Next.To.Position -= Travelled;
	}
	Next.Seconds = End - Time;
	Shots[Index].Seconds = Time - Start;
	Shots.Insert(Next, Index + 1);
	Preview->SetTime(Time + 0.002f);
}

void SEntranceMaker::RemoveShot()
{
	TArray<FEntranceShot>& Shots = Request.Cameras.Shots;
	const int32 Index = EntranceCameras::ShotAt(Shots, Preview->GetTime());
	if (Shots.Num() < 2 || !Shots.IsValidIndex(Index))
	{
		return;
	}
	Shots[Index > 0 ? Index - 1 : 1].Seconds += Shots[Index].Seconds;
	Shots.RemoveAt(Index);
}

void SEntranceMaker::GoTo(bool bEnd)
{
	const TArray<FEntranceShot>& Shots = Request.Cameras.Shots;
	const int32 Index = EntranceCameras::ShotAt(Shots, Preview->GetTime());
	if (Shots.IsValidIndex(Index) && Shots[Index].bMoves)
	{
		Preview->SetTime(bEnd ? EntranceCameras::EndOf(Shots, Index, Preview->GetSeconds()) - 0.01f : EntranceCameras::StartOf(Shots, Index) + 0.001f);
	}
	Preview->SetThroughCameras(true);
}

void SEntranceMaker::UseView(bool bEnd)
{
	if (FEntranceShot* Shot = CurrentShot())
	{
		const TArray<FEntranceShot>& Shots = Request.Cameras.Shots;
		const float Start = EntranceCameras::StartOf(Shots, EntranceCameras::ShotAt(Shots, Preview->GetTime()));
		if (bEnd && !Shot->bMoves)
		{
			Shot->To = Shot->From;
			Shot->bMoves = true;
		}
		EntranceCameras::SetFromView(bEnd ? Shot->To : Shot->From, Shot->bFollow, Start, Preview->GetTime(), Preview->GetPath(), Request.Location, Request.Yaw, Preview->GetViewAt(), Preview->GetViewLook());
		GoTo(bEnd);
	}
}

void SEntranceMaker::NewCameras()
{
	Request.Cameras.Shots = EntranceCameras::DefaultShots(Preview->GetSeconds());
	Request.Cameras.bKnown = true;
	Preview->SetThroughCameras(true);
	AddLog(TEXT("New cameras in the preview. Save changes puts them in the sequence."));
}

void SEntranceMaker::OpenSequence()
{
	UAnimSequence* Anim = nullptr;
	ULevelSequence* Sequence = nullptr;
	EntranceMaker::LoadAssets(Tables, FName(*FString::FromInt(Request.EntranceID)), Anim, Sequence);
	if (Sequence)
	{
		GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(Sequence);
	}
}

TSharedRef<SWidget> SEntranceMaker::MakeShotNumber(TFunction<float*(FEntranceShot&)> Field, float Lowest, float Highest, int32 Side)
{
	const auto Set = [this, Field, Lowest, Side](float Value)
	{
		if (FEntranceShot* Shot = CurrentShot())
		{
			*Field(*Shot) = Lowest > 0.f ? FMath::Max(Lowest, Value) : Value;
			if (Side >= 0)
			{
				GoTo(Side == 1);
			}
		}
	};
	return SNew(SNumericEntryBox<float>)
		.AllowSpin(true)
		.MinSliderValue(Lowest)
		.MaxSliderValue(Highest)
		.Value_Lambda([this, Field]()
		{
			FEntranceShot* Shot = CurrentShot();
			return Shot ? TOptional<float>(*Field(*Shot)) : TOptional<float>();
		})
		.OnValueChanged_Lambda(Set)
		.OnValueCommitted_Lambda([this, Set, Field](float Value, ETextCommit::Type How)
		{
			FEntranceShot* Shot = CurrentShot();
			if (Shot && How != ETextCommit::OnCleared && !FMath::IsNearlyEqual(*Field(*Shot), Value, 0.001f))
			{
				Set(Value);
			}
		});
}

TSharedRef<SWidget> SEntranceMaker::MakeShotVector(FEntranceView FEntranceShot::* View, FVector FEntranceView::* Field, int32 Side)
{
	TSharedRef<SHorizontalBox> Box = SNew(SHorizontalBox);
	for (int32 Axis = 0; Axis < 3; ++Axis)
	{
		Box->AddSlot().FillWidth(1.f).Padding(0, 0, Axis < 2 ? 4 : 0, 0)
		[
			MakeShotNumber([View, Field, Axis](FEntranceShot& Shot) { return &(Shot.*View.*Field)[Axis]; }, -800.f, 800.f, Side)
		];
	}
	return Box;
}

TSharedRef<SWidget> SEntranceMaker::MakeShotCheck(bool FEntranceShot::* Field)
{
	return SNew(SCheckBox)
		.IsChecked_Lambda([this, Field]() { const FEntranceShot* Shot = CurrentShot(); return Shot && Shot->*Field ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
		.OnCheckStateChanged_Lambda([this, Field](ECheckBoxState State)
		{
			if (FEntranceShot* Shot = CurrentShot())
			{
				Shot->*Field = State == ECheckBoxState::Checked;
				if (Field == &FEntranceShot::bMoves && Shot->bMoves)
				{
					Shot->To = Shot->From;
				}
			}
		});
}

FText SEntranceMaker::GetShotText() const
{
	const TArray<FEntranceShot>& Shots = Request.Cameras.Shots;
	if (Shots.Num() == 0)
	{
		return LOCTEXT("OtherCameras", "This sequence's cameras weren't made with this window. Press New cameras to replace them, or edit them in Sequencer.");
	}
	const int32 Index = EntranceCameras::ShotAt(Shots, Preview->GetTime());
	return FText::FromString(FString::Printf(TEXT("Shot %d of %d, %.1f to %.1f s"), Index + 1, Shots.Num(),
		EntranceCameras::StartOf(Shots, Index), EntranceCameras::EndOf(Shots, Index, Preview->GetSeconds())));
}

TSharedRef<SWidget> SEntranceMaker::MakeCameras()
{
	const auto HasShots = [this]() { return CurrentShot() != nullptr; };
	const auto HasEnd = [this]() { const FEntranceShot* Shot = CurrentShot(); return Shot && Shot->bMoves; };
	const TAttribute<bool> Several = TAttribute<bool>::Create(TAttribute<bool>::FGetter::CreateLambda([this]() { return Request.Cameras.Shots.Num() > 1; }));
	const TAttribute<bool> Free = TAttribute<bool>::Create(TAttribute<bool>::FGetter::CreateLambda([this]() { return !Preview->IsThroughCameras(); }));
	TSharedRef<SWidget> Buttons = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
		[
			AEWToolUI::ShowIf(HasShots, AEWToolUI::MakeButton(LOCTEXT("CutHere", "Cut here"), LOCTEXT("CutHereTip", "Start another shot at the current time."), [this]() { CutHere(); }))
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
		[
			AEWToolUI::ShowIf(HasShots, AEWToolUI::MakeButton(LOCTEXT("RemoveShot", "Remove shot"), LOCTEXT("RemoveShotTip", "Remove this shot. The one before it gets longer."), [this]() { RemoveShot(); }, Several))
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
		[
			AEWToolUI::ShowIf(HasShots, AEWToolUI::MakeButton(LOCTEXT("UseView", "Use this view"), LOCTEXT("UseViewTip", "Fly to a view in the preview, then give it to this shot."), [this]() { UseView(false); }, Free))
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
		[
			AEWToolUI::ShowIf(HasShots, AEWToolUI::MakeButton(LOCTEXT("UseEnd", "Use as end"), LOCTEXT("UseEndTip", "The camera glides to the view you flew to."), [this]() { UseView(true); }, Free))
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
		[
			AEWToolUI::MakeButton(LOCTEXT("NewCameras", "New cameras"), LOCTEXT("NewCamerasTip", "Start over with the standard shots."), [this]() { NewCameras(); })
		]
		+ SHorizontalBox::Slot().AutoWidth()
		[
			AEWToolUI::MakeButton(LOCTEXT("OpenSequence", "Sequencer"), LOCTEXT("OpenSequenceTip", "Open the saved sequence in Sequencer."), [this]() { OpenSequence(); })
		];
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			AEWToolUI::ShowIf([this]() { return !Preview->IsReady(); }, SNew(STextBlock)
				.AutoWrapText(true)
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.Text(LOCTEXT("CamerasLater", "Made with the entrance. Change them here afterwards.")))
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			AEWToolUI::ShowIf([this]() { return Preview->IsReady(); }, SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 2)
				[
					SNew(STextBlock).AutoWrapText(true).Text(this, &SEntranceMaker::GetShotText)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)
				[
					Buttons
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					AEWToolUI::ShowIf(HasShots, AEWToolUI::MakeFields({
						AEWToolUI::MakeRow(LOCTEXT("ShotLength", "Length"), MakeShotNumber([](FEntranceShot& Shot) { return &Shot.Seconds; }, 0.3f, 30.f, -1), LOCTEXT("ShotLengthTip", "Seconds. The last shot runs to the end.")),
						AEWToolUI::MakeRow(LOCTEXT("ShotFollow", "Moves along"), MakeShotCheck(&FEntranceShot::bFollow), LOCTEXT("ShotFollowTip", "Off = the camera doesn't travel with the wrestler.")),
						AEWToolUI::MakeRow(LOCTEXT("ShotPosition", "Position"), MakeShotVector(&FEntranceShot::From, &FEntranceView::Position, 0), LOCTEXT("ShotPositionTip", "Ahead, right and up from the wrestler's hips, in cm.")),
						AEWToolUI::MakeRow(LOCTEXT("ShotLook", "Look at"), MakeShotVector(&FEntranceShot::From, &FEntranceView::LookAt, 0), LOCTEXT("ShotLookTip", "Ahead, right and up from the wrestler's hips, in cm. 0 = the hips.")),
						AEWToolUI::MakeRow(LOCTEXT("ShotLens", "Lens"), MakeShotNumber([](FEntranceShot& Shot) { return &Shot.From.Lens; }, 8.f, 120.f, 0), LOCTEXT("ShotLensTip", "Focal length in mm. Higher = closer.")),
						AEWToolUI::MakeRow(LOCTEXT("ShotMoves", "End view"), MakeShotCheck(&FEntranceShot::bMoves), LOCTEXT("ShotMovesTip", "The camera glides from the view above to the one below.")),
						AEWToolUI::ShowIf(HasEnd, AEWToolUI::MakeRow(LOCTEXT("EndPosition", "End position"), MakeShotVector(&FEntranceShot::To, &FEntranceView::Position, 1), LOCTEXT("EndPositionTip", "Position at the end of the shot."))),
						AEWToolUI::ShowIf(HasEnd, AEWToolUI::MakeRow(LOCTEXT("EndLook", "End look at"), MakeShotVector(&FEntranceShot::To, &FEntranceView::LookAt, 1), LOCTEXT("EndLookTip", "Look at, at the end of the shot."))),
						AEWToolUI::ShowIf(HasEnd, AEWToolUI::MakeRow(LOCTEXT("EndLens", "End lens"), MakeShotNumber([](FEntranceShot& Shot) { return &Shot.To.Lens; }, 8.f, 120.f, 1), LOCTEXT("EndLensTip", "Another value than Lens = zoom."))),
						AEWToolUI::ShowIf(HasEnd, AEWToolUI::MakeRow(LOCTEXT("ShotSoft", "Soft start/stop"), MakeShotCheck(&FEntranceShot::bSoft), LOCTEXT("ShotSoftTip", "Off = the same speed all the way."))),
						AEWToolUI::MakeRow(LOCTEXT("FadeIn", "Fade in"), AEWToolUI::MakeFloat(&Request.Cameras.FadeIn), LOCTEXT("FadeInTip", "Seconds.")),
						AEWToolUI::MakeRow(LOCTEXT("FadeOut", "Fade out"), AEWToolUI::MakeFloat(&Request.Cameras.FadeOut), LOCTEXT("FadeOutTip", "Seconds.")) }))
				])
		];
}

FText SEntranceMaker::GetStatusText() const
{
	if (!Tables.IsUsable())
	{
		return LOCTEXT("NoTables", "Tables not loaded - check Settings.");
	}
	return Request.bEditing ? FText::FromString(FString::Printf(TEXT("Editing entrance %d"), Request.EntranceID))
		: LOCTEXT("StatusNew", "New entrance");
}

FText SEntranceMaker::GetSidecarText() const
{
	if (Request.FbxFile.IsEmpty())
	{
		return Request.bEditing ? LOCTEXT("KeepAnimation", "Keeps its animation unless you pick a new FBX.") : LOCTEXT("NoFbx", "No FBX picked.");
	}
	if (!Sidecar.bValid)
	{
		return LOCTEXT("NoSidecar", "No .json from the Blender add-on next to this FBX: set Location X under Advanced.");
	}
	return FText::FromString(FString::Printf(TEXT("From the add-on: %s, %.1f s, Start X %.0f"), *Sidecar.Sections, Sidecar.Seconds, Sidecar.StartX));
}

#undef LOCTEXT_NAMESPACE
