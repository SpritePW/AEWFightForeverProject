#include "AEWToolUI.h"
#include "AEWPackaging.h"

#include "AssetData.h"
#include "AssetRegistryModule.h"
#include "ContentBrowserMenuContexts.h"
#include "ContentBrowserModule.h"
#include "EditorStyleSet.h"
#include "Engine/PrimaryAssetLabel.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "IContentBrowserSingleton.h"
#include "IDetailsView.h"
#include "ISettingsModule.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "ToolMenus.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "AEWToolUI"

class SLiveNumber : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SLiveNumber) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, TFunction<float*()> InField, float InStep, float InLowest, TFunction<void()> InOnChanged)
	{
		Field = InField;
		Step = InStep;
		Lowest = InLowest;
		OnChanged = InOnChanged;
		ChildSlot
		[
			SAssignNew(Input, SEditableTextBox)
			.SelectAllTextWhenFocused(true)
			.SelectAllTextOnCommit(true)
			.ClearKeyboardFocusOnCommit(false)
			.Text(this, &SLiveNumber::GetText)
			.OnTextChanged(this, &SLiveNumber::OnTyped)
			.OnTextCommitted(this, &SLiveNumber::OnEntered)
		];
	}

	virtual FReply OnPreviewMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		if (Event.GetEffectingButton() != EKeys::LeftMouseButton || Input->HasKeyboardFocus() || !Field())
		{
			return FReply::Unhandled();
		}
		Dragged = 0.f;
		bDragging = false;
		return FReply::Handled().CaptureMouse(SharedThis(this));
	}

	virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		if (!HasMouseCapture())
		{
			return FReply::Unhandled();
		}
		Dragged += Event.GetCursorDelta().X;
		if (!bDragging && FMath::Abs(Dragged) < 4.f)
		{
			return FReply::Handled();
		}
		bDragging = true;
		if (const float* Value = Field())
		{
			Set(*Value + Event.GetCursorDelta().X * Step * (Event.IsShiftDown() ? 10.f : 1.f));
		}
		return FReply::Handled();
	}

	virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		if (!HasMouseCapture())
		{
			return FReply::Unhandled();
		}
		FReply Reply = FReply::Handled().ReleaseMouseCapture();
		if (!bDragging)
		{
			Reply.SetUserFocus(Input.ToSharedRef(), EFocusCause::Mouse);
		}
		bDragging = false;
		return Reply;
	}

	virtual FCursorReply OnCursorQuery(const FGeometry& Geometry, const FPointerEvent& Event) const override
	{
		return HasMouseCapture() && bDragging ? FCursorReply::Cursor(EMouseCursor::ResizeLeftRight) : FCursorReply::Unhandled();
	}

private:
	FString Shown() const
	{
		const float* Value = Field();
		if (!Value)
		{
			return FString();
		}
		FString Out = FString::Printf(TEXT("%.2f"), *Value);
		while (Out.RemoveFromEnd(TEXT("0")))
		{
		}
		Out.RemoveFromEnd(TEXT("."));
		return Out == TEXT("-0") ? TEXT("0") : Out;
	}

	FText GetText() const
	{
		const float* Value = Field();
		if (!Input.IsValid() || !Input->HasKeyboardFocus() || !Value || *Value != Last)
		{
			Typed = Shown();
			Last = Value ? *Value : 0.f;
		}
		return FText::FromString(Typed);
	}

	void OnTyped(const FText& Text)
	{
		if (!Input.IsValid() || !Input->HasKeyboardFocus())
		{
			return;
		}
		Typed = Text.ToString();
		const FString Number = Typed.TrimStartAndEnd().Replace(TEXT(","), TEXT("."));
		if (Number.IsNumeric() && Number != TEXT("-") && Number != TEXT(".") && Number != TEXT("-.") && Number != Shown())
		{
			Set(FCString::Atof(*Number));
		}
	}

	void OnEntered(const FText& Text, ETextCommit::Type How)
	{
		Typed = Shown();
	}

	void Set(float Value)
	{
		if (float* Target = Field())
		{
			*Target = FMath::Max(Lowest, Value);
			Last = *Target;
			if (OnChanged)
			{
				OnChanged();
			}
		}
	}

	TFunction<float*()> Field;
	TFunction<void()> OnChanged;
	TSharedPtr<SEditableTextBox> Input;
	mutable FString Typed;
	mutable float Last = 0.f;
	float Step = 1.f;
	float Lowest = 0.f;
	float Dragged = 0.f;
	bool bDragging = false;
};

namespace AEWToolUI
{
	TSharedRef<SWidget> MakeToolbar(TSharedRef<SWidget> Buttons, const TAttribute<FText>& Status, TSharedPtr<SWidget> StatusRight)
	{
		TSharedRef<SVerticalBox> Box = SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				Buttons
			];
		if (Status.IsBound() || !Status.Get().IsEmpty())
		{
			TSharedRef<SHorizontalBox> Line = SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					.Text(Status)
				];
			if (StatusRight.IsValid())
			{
				Line->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(12, 0, 0, 0)
				[
					StatusRight.ToSharedRef()
				];
			}
			Box->AddSlot().AutoHeight().Padding(0, 4, 0, 0)
			[
				Line
			];
		}
		return SNew(SBorder)
			.BorderImage(FEditorStyle::GetBrush("ToolPanel.GroupBorder"))
			.Padding(FMargin(6.f, 4.f))
			[
				Box
			];
	}

	TSharedRef<SWidget> MakeSidePanel(TSharedRef<SWidget> Content)
	{
		return SNew(SScrollBox)
			+ SScrollBox::Slot().Padding(6.f, 0.f, 2.f, 0.f)
			[
				Content
			];
	}

	TSharedRef<SWidget> MakeBody(TSharedPtr<SWidget> Left, TSharedRef<SWidget> Right, const FString* LogText, float LeftFraction)
	{
		TSharedRef<SWidget> Top = Right;
		if (Left.IsValid())
		{
			Top = SNew(SSplitter)
				+ SSplitter::Slot().Value(LeftFraction)
				[
					Left.ToSharedRef()
				]
				+ SSplitter::Slot().Value(1.f - LeftFraction)
				[
					Right
				];
		}
		return SNew(SBox).Padding(6.f)
			[
				SNew(SSplitter)
				.Orientation(Orient_Vertical)
				+ SSplitter::Slot().Value(0.82f)
				[
					Top
				]
				+ SSplitter::Slot().Value(0.18f)
				[
					MakeLog(LogText)
				]
			];
	}

	TSharedRef<SWidget> MakeSection(const FText& Title, TSharedRef<SWidget> Content, bool bCollapsed)
	{
		return SNew(SExpandableArea)
			.InitiallyCollapsed(bCollapsed)
			.BorderImage(FEditorStyle::GetBrush("ToolPanel.GroupBorder"))
			.AreaTitle(Title)
			.AreaTitleFont(FEditorStyle::GetFontStyle("DetailsView.CategoryFontStyle"))
			.Padding(FMargin(8.f, 4.f, 8.f, 8.f))
			.BodyContent()
			[
				Content
			];
	}

	TSharedRef<SWidget> MakeFields(const TArray<TSharedRef<SWidget>>& Rows)
	{
		TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
		for (const TSharedRef<SWidget>& Row : Rows)
		{
			Box->AddSlot().AutoHeight()[ Row ];
		}
		return Box;
	}

	TSharedRef<SWidget> MakeToolWindow(const FToolWindow& Window)
	{
		TSharedRef<SHorizontalBox> Buttons = SNew(SHorizontalBox);
		for (const TSharedRef<SWidget>& Button : Window.Files)
		{
			Buttons->AddSlot().AutoWidth().Padding(0, 0, 4, 0)[ Button ];
		}
		if (Window.Files.Num() > 0 && Window.Actions.Num() > 0)
		{
			Buttons->AddSlot().AutoWidth()[ SNew(SBox).WidthOverride(12.f) ];
		}
		for (const TSharedRef<SWidget>& Button : Window.Actions)
		{
			Buttons->AddSlot().AutoWidth().Padding(0, 0, 4, 0)[ Button ];
		}
		Buttons->AddSlot().FillWidth(1.f)[ SNullWidget::NullWidget ];
		for (const TSharedRef<SWidget>& Button : Window.Maintenance)
		{
			Buttons->AddSlot().AutoWidth().Padding(4, 0, 0, 0)[ Button ];
		}

		TSharedRef<SVerticalBox> Sections = SNew(SVerticalBox);
		const auto Add = [&Sections](const TSharedRef<SWidget>& Section)
		{
			Sections->AddSlot().AutoHeight().Padding(0, 0, 0, 6)[ Section ];
		};
		for (const TSharedRef<SWidget>& Section : Window.Main)
		{
			Add(Section);
		}
		if (Window.Advanced.IsValid())
		{
			Add(MakeSection(LOCTEXT("AdvancedSection", "Advanced"), Window.Advanced.ToSharedRef(), true));
		}
		if (Window.Packaging.IsValid())
		{
			Add(Window.Packaging.ToSharedRef());
		}
		if (Window.Settings)
		{
			Add(MakeSection(LOCTEXT("SettingsSection", "Settings"), MakeSettingsView(Window.Settings), true));
		}
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[ MakeToolbar(Buttons, Window.Status, Window.StatusRight) ]
			+ SVerticalBox::Slot().FillHeight(1.f)[ MakeBody(Window.List, MakeSidePanel(Sections), Window.Log, 0.5f) ];
	}

	FAssetData FindAsset(const FString& Path)
	{
		return FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get().GetAssetByObjectPath(FName(*Path));
	}

	TSharedRef<SWidget> MakeRow(const FText& Label, TSharedRef<SWidget> Content, const FText& Tooltip, float LabelWidth)
	{
		return SNew(SHorizontalBox)
			.ToolTipText(Tooltip)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 2, 8, 2)
			[
				SNew(SBox).WidthOverride(LabelWidth)
				[
					SNew(STextBlock).Text(Label)
				]
			]
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(0, 2)
			[
				Content
			];
	}

	TSharedRef<SWidget> MakeTextField(FString* Target)
	{
		return SNew(SEditableTextBox)
			.Text_Lambda([Target]() { return FText::FromString(*Target); })
			.OnTextChanged_Lambda([Target](const FText& T) { *Target = T.ToString(); });
	}

	template <typename NumberType>
	static TSharedRef<SWidget> NumberField(NumberType* Target, TOptional<NumberType> Lowest)
	{
		return SNew(SNumericEntryBox<NumberType>)
			.AllowSpin(false)
			.Value_Lambda([Target]() { return TOptional<NumberType>(*Target); })
			.OnValueCommitted_Lambda([Target, Lowest](NumberType Value, ETextCommit::Type) { *Target = Lowest.IsSet() ? FMath::Max(Value, Lowest.GetValue()) : Value; });
	}

	TSharedRef<SWidget> MakeNumber(int32* Target, int32 Lowest)
	{
		return NumberField<int32>(Target, Lowest);
	}

	TSharedRef<SWidget> MakeFloat(float* Target, float Step, TFunction<void()> OnChanged)
	{
		return MakeLiveNumber([Target]() { return Target; }, Step, -MAX_flt, OnChanged);
	}

	TSharedRef<SWidget> MakeLiveNumber(TFunction<float*()> Field, float Step, float Lowest, TFunction<void()> OnChanged)
	{
		return SNew(SLiveNumber, Field, Step, Lowest, OnChanged);
	}

	TSharedRef<SWidget> MakeCheck(bool* Target)
	{
		return SNew(SCheckBox)
			.IsChecked_Lambda([Target]() { return *Target ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([Target](ECheckBoxState State) { *Target = State == ECheckBoxState::Checked; });
	}

	TSharedRef<SWidget> MakeIdField(int32* Target, TFunction<void()> OnNextFree)
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 0, 4, 0)
			[
				MakeNumber(Target)
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				MakeButton(LOCTEXT("NextFree", "Next free"), FText::GetEmpty(), MoveTemp(OnNextFree))
			];
	}

	TSharedRef<SWidget> ShowIf(TFunction<bool()> Test, TSharedRef<SWidget> Content)
	{
		return SNew(SBox)
			.Visibility_Lambda([Test]() { return Test() ? EVisibility::Visible : EVisibility::Collapsed; })
			[
				Content
			];
	}

	TSharedRef<SWidget> EnableIf(TFunction<bool()> Test, TSharedRef<SWidget> Content)
	{
		return SNew(SBox)
			.IsEnabled_Lambda([Test]() { return Test(); })
			[
				Content
			];
	}

	TSharedRef<SWidget> MakeChunkField(int32* Target, TFunction<FString()> LabelPackage)
	{
		struct FHint
		{
			int32 Chunk = MIN_int32;
			int32 LabelChunk = 0;
			double Time = 0.0;
			FText Text;
		};
		TSharedRef<FHint> Hint = MakeShared<FHint>();
		const auto Update = [Hint, Target, LabelPackage]()
		{
			const double Now = FPlatformTime::Seconds();
			if (Hint->Chunk != *Target || Now > Hint->Time + 1.0)
			{
				const FString Package = LabelPackage ? LabelPackage() : FString();
				const UPrimaryAssetLabel* Label = AEWPackaging::FindLabelAsset(Package);
				Hint->Chunk = *Target;
				Hint->Time = Now;
				Hint->LabelChunk = Label ? Label->Rules.ChunkId : 0;
				Hint->Text = AEWPackaging::DescribeChunk(Package, *Target);
			}
		};
		const auto SetChunk = [Hint, Target, LabelPackage](int32 Chunk)
		{
			const FString Package = LabelPackage ? LabelPackage() : FString();
			UPrimaryAssetLabel* Label = AEWPackaging::FindLabelAsset(Package);
			*Target = FMath::Clamp(Chunk, 0, 9999);
			if (Label && *Target > 0 && (AEWPackaging::IsEssentialLabel(Package) || !AEWPackaging::IsReservedChunk(*Target)))
			{
				if (!AEWPackaging::IsEssentialLabel(Package))
				{
					AEWPackaging::SetLabelChunk(Label, *Target);
				}
				*Target = 0;
			}
			Hint->Time = 0.0;
		};
		const auto Menu = [SetChunk, LabelPackage]() -> TSharedRef<SWidget>
		{
			FMenuBuilder Builder(true, nullptr);
			Builder.AddMenuEntry(LOCTEXT("ChunkAuto", "Automatic"), LOCTEXT("ChunkAutoTip", "The chunk it has, else the next free one."), FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([SetChunk]() { SetChunk(0); })));
			Builder.AddMenuEntry(LOCTEXT("ChunkFree", "Next free"), LOCTEXT("ChunkFreeTip", "A pak of its own."), FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([SetChunk]() { SetChunk(AEWPackaging::NextFreeChunkId()); })));
			TMap<int32, TArray<FString>> Mods;
			AEWPackaging::GetModsByChunk(Mods, LabelPackage ? LabelPackage() : FString());
			if (Mods.Num() > 0)
			{
				Builder.BeginSection(NAME_None, LOCTEXT("ChunkWith", "Pack with"));
				for (const TPair<int32, TArray<FString>>& Pair : Mods)
				{
					const int32 Chunk = Pair.Key;
					Builder.AddMenuEntry(FText::FromString(FString::Printf(TEXT("%d  %s"), Chunk, *FString::Join(Pair.Value, TEXT(", ")))), FText::GetEmpty(), FSlateIcon(),
						FUIAction(FExecuteAction::CreateLambda([SetChunk, Chunk]() { SetChunk(Chunk); })));
				}
				Builder.EndSection();
			}
			return Builder.MakeWidget();
		};
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 0, 4, 0)
				[
					SNew(SNumericEntryBox<int32>)
					.AllowSpin(false)
					.UndeterminedString(LOCTEXT("ChunkUnset", "auto"))
					.Value_Lambda([Hint, Target, Update]()
					{
						Update();
						const int32 Chunk = *Target > 0 ? *Target : Hint->LabelChunk;
						return Chunk > 0 ? TOptional<int32>(Chunk) : TOptional<int32>();
					})
					.OnValueCommitted_Lambda([SetChunk](int32 Value, ETextCommit::Type) { SetChunk(Value); })
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SComboButton)
					.ToolTipText(LOCTEXT("ChunkPickTip", "Automatic, a pak of its own, or together with a mod you already have."))
					.OnGetMenuContent_Lambda(Menu)
					.ButtonContent()
					[
						SNew(STextBlock).Text(LOCTEXT("ChunkPick", "Pick"))
					]
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 0)
			[
				SNew(STextBlock)
				.AutoWrapText(true)
				.Text_Lambda([Hint, Update]() { Update(); return Hint->Text; })
				.ColorAndOpacity_Lambda([Target]() { return *Target > 0 && AEWPackaging::IsReservedChunk(*Target) ? FSlateColor(FLinearColor::Red) : FSlateColor::UseSubduedForeground(); })
			];
	}

	TSharedRef<SWidget> MakePackagingSection(int32* Chunk, TFunction<FString()> LabelPackage)
	{
		return MakeSection(LOCTEXT("PackagingSection", "Packaging"), MakeRow(LOCTEXT("ChunkRow", "Chunk"), MakeChunkField(Chunk, MoveTemp(LabelPackage)),
			LOCTEXT("ChunkRowTip", "Everything in the same chunk is one mod. 1 to 11 are reserved.")));
	}

	TSharedRef<SWidget> MakeSettingsView(UObject* Settings)
	{
		FPropertyEditorModule& PropertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
		FDetailsViewArgs Args;
		Args.bAllowSearch = true;
		Args.bHideSelectionTip = true;
		Args.bShowOptions = false;
		Args.NameAreaSettings = FDetailsViewArgs::HideNameArea;
		TSharedRef<IDetailsView> View = PropertyEditor.CreateDetailView(Args);
		View->SetObject(Settings);
		return SNew(SBox).MaxDesiredHeight(500.f)
			[
				View
			];
	}

	TSharedRef<SWidget> MakeLog(const FString* LogText)
	{
		return SNew(SMultiLineEditableTextBox)
			.IsReadOnly(true)
			.AutoWrapText(true)
			.Text_Lambda([LogText]() { return FText::FromString(LogText ? *LogText : FString()); });
	}

	static TSharedRef<SWidget> Button(const FText& Text, const FText& Tooltip, TFunction<void()> OnClicked, const TAttribute<bool>& IsEnabled, const TCHAR* Style)
	{
		TSharedRef<SButton> B = SNew(SButton)
			.Text(Text)
			.ToolTipText(Tooltip)
			.IsEnabled(IsEnabled)
			.OnClicked_Lambda([OnClicked]() { if (OnClicked) { OnClicked(); } return FReply::Handled(); });
		if (Style)
		{
			B->SetButtonStyle(&FEditorStyle::Get().GetWidgetStyle<FButtonStyle>(Style));
			B->SetForegroundColor(FLinearColor::White);
		}
		return B;
	}

	TSharedRef<SWidget> MakeButton(const FText& Text, const FText& Tooltip, TFunction<void()> OnClicked, const TAttribute<bool>& IsEnabled)
	{
		return Button(Text, Tooltip, MoveTemp(OnClicked), IsEnabled, nullptr);
	}

	TSharedRef<SWidget> MakePrimaryButton(const FText& Text, const FText& Tooltip, TFunction<void()> OnClicked, const TAttribute<bool>& IsEnabled)
	{
		return Button(Text, Tooltip, MoveTemp(OnClicked), IsEnabled, TEXT("FlatButton.Success"));
	}

	TSharedRef<SWidget> MakeOrSaveButton(const FText& MakeText, TFunction<bool()> IsEditing, TFunction<bool()> CanClick, TFunction<void()> OnClicked)
	{
		TSharedRef<SButton> B = SNew(SButton)
			.Text_Lambda([MakeText, IsEditing]() { return IsEditing() ? LOCTEXT("SaveChanges", "Save changes") : MakeText; })
			.IsEnabled_Lambda([CanClick]() { return CanClick(); })
			.OnClicked_Lambda([OnClicked]() { OnClicked(); return FReply::Handled(); });
		B->SetButtonStyle(&FEditorStyle::Get().GetWidgetStyle<FButtonStyle>("FlatButton.Success"));
		B->SetForegroundColor(FLinearColor::White);
		return B;
	}

	TSharedRef<SWidget> MakeDangerButton(const FText& Text, const FText& Tooltip, TFunction<void()> OnClicked, const TAttribute<bool>& IsEnabled)
	{
		return Button(Text, Tooltip, MoveTemp(OnClicked), IsEnabled, TEXT("FlatButton.Danger"));
	}

	void OpenSettings(FName SectionName)
	{
		if (ISettingsModule* SettingsModule = FModuleManager::GetModulePtr<ISettingsModule>("Settings"))
		{
			SettingsModule->ShowViewer("Project", "Plugins", SectionName);
		}
	}

	TSharedRef<SWidget> MakeAssetButton(const FText& Text, const FText& Tooltip, const TArray<FName>& Classes, FAssetTest Fits, FAssetAction OnPicked)
	{
		return SNew(SComboButton)
			.ToolTipText(Tooltip)
			.ContentPadding(FMargin(4.f, 2.f))
			.VAlign(VAlign_Center)
			.OnGetMenuContent_Lambda([Classes, Fits, OnPicked]() -> TSharedRef<SWidget>
			{
				FAssetPickerConfig Config;
				Config.Filter.ClassNames = Classes;
				Config.Filter.PackagePaths.Add(TEXT("/Game"));
				Config.Filter.bRecursivePaths = true;
				Config.SelectionMode = ESelectionMode::Single;
				Config.InitialAssetViewType = EAssetViewType::List;
				Config.bAllowDragging = false;
				Config.bCanShowClasses = false;
				if (Fits)
				{
					Config.OnShouldFilterAsset = FOnShouldFilterAsset::CreateLambda([Fits](const FAssetData& Asset) { return !Fits(Asset); });
				}
				Config.OnAssetSelected = FOnAssetSelected::CreateLambda([OnPicked](const FAssetData& Asset)
				{
					if (Asset.IsValid())
					{
						const FAssetData Picked = Asset;
						FSlateApplication::Get().DismissAllMenus();
						OnPicked(Picked);
					}
				});
				return SNew(SBox).WidthOverride(420.f).HeightOverride(480.f)
					[
						FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser").Get().CreateAssetPicker(Config)
					];
			})
			.ButtonContent()
			[
				SNew(STextBlock).Text(Text)
			];
	}

	void AddAssetEntry(const TArray<FName>& Classes, FName EntryName, const FText& Label, const FText& Tooltip, FAssetTest Fits, FAssetAction OnClicked)
	{
		for (const FName Class : Classes)
		{
			UToolMenu* Menu = UToolMenus::Get()->ExtendMenu(FName(*(TEXT("ContentBrowser.AssetContextMenu.") + Class.ToString())));
			if (!Menu)
			{
				continue;
			}
			Menu->FindOrAddSection("GetAssetActions").AddDynamicEntry(EntryName, FNewToolMenuSectionDelegate::CreateLambda([=](FToolMenuSection& Section)
			{
				const UContentBrowserAssetContextMenuContext* Context = Section.FindContext<UContentBrowserAssetContextMenuContext>();
				if (!Context || Context->SelectedObjects.Num() != 1 || !Context->SelectedObjects[0].IsValid())
				{
					return;
				}
				const FAssetData Asset(Context->SelectedObjects[0].Get());
				if (!Fits || Fits(Asset))
				{
					Section.AddMenuEntry(EntryName, Label, Tooltip, FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([OnClicked, Asset]() { OnClicked(Asset); })));
				}
			}));
		}
	}
}

#undef LOCTEXT_NAMESPACE
