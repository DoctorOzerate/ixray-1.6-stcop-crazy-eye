#pragma once

#include "../../xrUI/Widgets/UIWindow.h"

class CBlend;
class CInventoryItem;
class IRenderVisual;
class CUI3dStatic;
class CUIStatic;
class CUIXml;
class CBoneInstance;

// Live 3D model of the player character shown on the free left side of the inventory.
class CUIActorPreviewWnd final : public CUIWindow
{
	using inherited = CUIWindow;

public:
	CUIActorPreviewWnd();
	virtual ~CUIActorPreviewWnd();

	bool InitFromXml(CUIXml& Xml, const char* Path);
	void RefreshVisual(bool Force = false);
	void Tick();
	void ResetView();
	void SetCaptionText(const char* Text);
	void RenderAdjust();
	void RestoreBaseAnimations();

	virtual bool OnMouseAction(float x, float y, EUIMessages mouseAction) override;
	virtual void Show(bool status) override;

private:
	enum class ETorsoPhase : u8
	{
		Idle,
		Holster,
		Draw
	};

	void ApplyRotation();
	bool PlayMotion(const shared_str& Name);
	bool PlayMotionBlend(const shared_str& Name, CBlend** OutBlend);
	void CloseMotions();
	void AttachLookCallback();
	void UpdateLookAt();
	void UpdateLookSmoothing(float DeltaTime);
	shared_str TorsoIdleName(u32 Slot) const;
	void SetTorsoAnimation(const shared_str& Name);
	void BeginTorsoSwitch(u32 NewSlot);
	void StartTorsoDraw();
	void FinishTorsoSwitch();
	bool IsTorsoTransitionFinished() const;
	bool IsBlendFinished(const CBlend* Blend) const;
	void ScheduleIdleVariety();
	void StartIdleVariety();
	void UpdateAttachment(CInventoryItem* Item);
	void RefreshHeldItem();
	void UpdateTorch();
	void UpdateHandDevice();
	CInventoryItem* FindHandDeviceItem();
	void UpdateHeadKick(float DeltaTime);
	bool IsCursorOverHead();
	void TriggerHeadKick();
	static void _BCL LookAtCursorCallback(CBoneInstance* Bone);

	CUI3dStatic* Model = nullptr;
	CUIStatic* Caption = nullptr;
	shared_str PreviewAnimation;
	shared_str DefaultTorsoAnimation;
	shared_str TorsoAnimation;
	shared_str HeadAnimation;
	shared_str FallbackAnimation;
	shared_str VisualName;
	float RotationY = 0.0f;
	float InitialRotationY = 0.0f;
	float AutoRotateSpeed = 0.0f;
	float DragRotateSpeed = 0.0f;
	u32 LastTickTime = 0;
	shared_str LookBoneName;
	Fvector2 LookAnchor{};
	float LookYaw = 0.0f;
	float LookPitch = 0.0f;
	float LookTargetYaw = 0.0f;
	float LookTargetPitch = 0.0f;
	float LookYawLimit = 0.0f;
	float LookPitchLimit = 0.0f;
	float LookSpeed = 8.0f;
	float LookDepth = 420.0f;
	bool bLookAtCursor = true;

	// Neutral head orientation (empty-hand idle) + cursor yaw/pitch; otherwise weapon poses
	// bring their own head rotation and the look-at no longer turns the head fully.
	Fmatrix HeadNeutral;
	bool bCaptureHeadNeutral = false;
	bool bHeadNeutralValid = false;

	// Clicking the head gives a short damped flinch (a poke reaction).
	Fvector2 HeadClickCenter{0.47f, 0.132f};
	Fvector2 HeadClickRadius{0.11f, 0.05f};
	float HeadKickAngle = 0.17f;
	float HeadKickDuration = 0.5f;
	float HeadKickTime = 0.0f;
	float HeadKickPitch = 0.0f;
	float HeadKickYaw = 0.0f;

	ETorsoPhase TorsoPhase = ETorsoPhase::Idle;
	u32 SettledTorsoSlot = 0;
	u32 PendingTorsoSlot = 0;
	CBlend* TorsoBlend = nullptr;
	CBlend* IdleVarietyBlend = nullptr;
	u32 IdleVarietyNextTime = 0;
	u32 IdleVarietyStartTime = 0;
	shared_str AnimationOverride;
	CInventoryItem* ShownItem = nullptr;
	IRenderVisual* HeldItemVisual = nullptr;
	CInventoryItem* HeldItemSource = nullptr;
	IRenderVisual* TorchVisual = nullptr;
	CInventoryItem* TorchSource = nullptr;
	IRenderVisual* DeviceVisual = nullptr;
	CInventoryItem* DeviceSource = nullptr;
};
