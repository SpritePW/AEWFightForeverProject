#pragma once

#include "CoreMinimal.h"
#include "Framework/Docking/TabManager.h"
#include "Widgets/SWidget.h"
#include "Input/Reply.h"
#include "Misc/Attribute.h"

class UObject;
struct FAssetData;

struct FToolWindow
{
	TArray<TSharedRef<SWidget>> Files;
	TArray<TSharedRef<SWidget>> Actions;
	TArray<TSharedRef<SWidget>> Maintenance;
	TAttribute<FText> Status;
	TSharedPtr<SWidget> StatusRight;
	TSharedPtr<SWidget> List;
	TArray<TSharedRef<SWidget>> Main;
	TSharedPtr<SWidget> Advanced;
	TSharedPtr<SWidget> Packaging;
	UObject* Settings = nullptr;
	const FString* Log = nullptr;
};

namespace AEWToolUI
{
	AEWMODDINGCORE_API TSharedRef<SWidget> MakeToolWindow(const FToolWindow& Window);

	AEWMODDINGCORE_API TSharedRef<SWidget> MakeFields(const TArray<TSharedRef<SWidget>>& Rows);

	AEWMODDINGCORE_API FAssetData FindAsset(const FString& Path);

	AEWMODDINGCORE_API TSharedRef<SWidget> MakeToolbar(TSharedRef<SWidget> Buttons, const TAttribute<FText>& Status = TAttribute<FText>(), TSharedPtr<SWidget> StatusRight = nullptr);

	AEWMODDINGCORE_API TSharedRef<SWidget> MakeBody(TSharedPtr<SWidget> Left, TSharedRef<SWidget> Right, const FString* LogText, float LeftFraction = 0.58f);

	AEWMODDINGCORE_API TSharedRef<SWidget> MakeSidePanel(TSharedRef<SWidget> Content);

	AEWMODDINGCORE_API TSharedRef<SWidget> MakeSection(const FText& Title, TSharedRef<SWidget> Content, bool bCollapsed = false);

	AEWMODDINGCORE_API TSharedRef<SWidget> MakeRow(const FText& Label, TSharedRef<SWidget> Content, const FText& Tooltip = FText::GetEmpty(), float LabelWidth = 100.f);

	AEWMODDINGCORE_API TSharedRef<SWidget> MakeTextField(FString* Target);

	AEWMODDINGCORE_API TSharedRef<SWidget> MakeNumber(int32* Target, int32 Lowest = 0);

	AEWMODDINGCORE_API TSharedRef<SWidget> MakeFloat(float* Target, float Step = 0.01f, TFunction<void()> OnChanged = nullptr);

	AEWMODDINGCORE_API TSharedRef<SWidget> MakeLiveNumber(TFunction<float*()> Field, float Step, float Lowest, TFunction<void()> OnChanged);

	AEWMODDINGCORE_API TSharedRef<SWidget> MakeCheck(bool* Target);

	AEWMODDINGCORE_API TSharedRef<SWidget> MakeIdField(int32* Target, TFunction<void()> OnNextFree);

	AEWMODDINGCORE_API TSharedRef<SWidget> ShowIf(TFunction<bool()> Test, TSharedRef<SWidget> Content);

	AEWMODDINGCORE_API TSharedRef<SWidget> EnableIf(TFunction<bool()> Test, TSharedRef<SWidget> Content);

	AEWMODDINGCORE_API TSharedRef<SWidget> MakeChunkField(int32* Target, TFunction<FString()> LabelPackage);

	AEWMODDINGCORE_API TSharedRef<SWidget> MakePackagingSection(int32* Chunk, TFunction<FString()> LabelPackage);

	AEWMODDINGCORE_API TSharedRef<SWidget> MakeSettingsView(UObject* Settings);

	AEWMODDINGCORE_API TSharedRef<SWidget> MakeLog(const FString* LogText);

	AEWMODDINGCORE_API TSharedRef<SWidget> MakeButton(const FText& Text, const FText& Tooltip, TFunction<void()> OnClicked, const TAttribute<bool>& IsEnabled = true);

	AEWMODDINGCORE_API TSharedRef<SWidget> MakePrimaryButton(const FText& Text, const FText& Tooltip, TFunction<void()> OnClicked, const TAttribute<bool>& IsEnabled = true);

	AEWMODDINGCORE_API TSharedRef<SWidget> MakeOrSaveButton(const FText& MakeText, TFunction<bool()> IsEditing, TFunction<bool()> CanClick, TFunction<void()> OnClicked);

	AEWMODDINGCORE_API TSharedRef<SWidget> MakeDangerButton(const FText& Text, const FText& Tooltip, TFunction<void()> OnClicked, const TAttribute<bool>& IsEnabled = true);

	AEWMODDINGCORE_API void OpenSettings(FName SectionName);

	using FAssetTest = TFunction<bool(const FAssetData&)>;
	using FAssetAction = TFunction<void(const FAssetData&)>;

	AEWMODDINGCORE_API TSharedRef<SWidget> MakeAssetButton(const FText& Text, const FText& Tooltip, const TArray<FName>& Classes, FAssetTest Fits, FAssetAction OnPicked);

	template <typename PanelType>
	void EditIn(FName Tab, const TWeakPtr<PanelType>& Panel, const FAssetData& Asset)
	{
		FGlobalTabmanager::Get()->TryInvokeTab(Tab);
		if (TSharedPtr<PanelType> Open = Panel.Pin())
		{
			Open->EditAsset(Asset);
		}
	}

	AEWMODDINGCORE_API void AddAssetEntry(const TArray<FName>& Classes, FName EntryName, const FText& Label, const FText& Tooltip, FAssetTest Fits, FAssetAction OnClicked);
}
