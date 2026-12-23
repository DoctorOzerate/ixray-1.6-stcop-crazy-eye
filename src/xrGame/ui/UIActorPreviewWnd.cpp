#include "StdAfx.h"
#include "UIActorPreviewWnd.h"

#include "../../xrUI/Widgets/UI3dStatic.h"
#include "../../xrUI/Widgets/UIStatic.h"
#include "../../xrUI/UIXmlInit.h"
#include "../../xrUI/xrUIXmlParser.h"
#include "../../xrUI/UICursor.h"
#include "../../xrEngine/device.h"
#include "../../xrEngine/Render.h"
#include "../../xrSound/Sound.h"
#include "../../Include/xrRender/animation_blend.h"
#include "../../Include/xrRender/Kinematics.h"
#include "../../Include/xrRender/KinematicsAnimated.h"
#include "../../Include/xrRender/RenderVisual.h"
#include "../Level.h"
#include "../Actor.h"
#include "../Inventory.h"
#include "../InventoryOwner.h"
#include "../eatable_item.h"
#include "../inventory_item.h"
#include "../HudItem.h"
#include "../Weapon.h"
#include "../Missile.h"
#include "../attachable_item.h"
#include "../Torch.h"
#include "../player_hud.h"

namespace
{
	CUIActorPreviewWnd* g_ActorPreviewWnd = nullptr;
}

CUIActorPreviewWnd::CUIActorPreviewWnd()
{
	g_ActorPreviewWnd = this;
	Show(false);
}

CUIActorPreviewWnd::~CUIActorPreviewWnd()
{
	if (g_ActorPreviewWnd == this)
		g_ActorPreviewWnd = nullptr;

	if (Model)
		Model->ClearAllAttachments();
	if (HeldItemVisual)
	{
		::Render->model_Delete(HeldItemVisual);
		HeldItemVisual = nullptr;
	}
	if (TorchVisual)
	{
		::Render->model_Delete(TorchVisual);
		TorchVisual = nullptr;
	}
	if (DeviceVisual)
	{
		::Render->model_Delete(DeviceVisual);
		DeviceVisual = nullptr;
	}
}

bool CUIActorPreviewWnd::InitFromXml(CUIXml& Xml, const char* Path)
{
	if (!Xml.NavigateToNode(Path, 0))
		return false;

	CUIXmlInit::InitWindow(Xml, Path, 0, this);

	string256 Node;

	xr_strconcat(Node, Path, ":background");
	if (Xml.NavigateToNode(Node, 0))
	{
		auto* Background = new CUIStatic();
		Background->SetAutoDelete(true);
		CUIXmlInit::InitStatic(Xml, Node, 0, Background);
		AttachChild(Background);
	}

	xr_strconcat(Node, Path, ":model");
	if (Xml.NavigateToNode(Node, 0))
	{
		Model = new CUI3dStatic();
		Model->SetAutoDelete(true);
		CUIXmlInit::InitStatic(Xml, Node, 0, Model);
		AttachChild(Model);
	}

	xr_strconcat(Node, Path, ":caption");
	if (Xml.NavigateToNode(Node, 0))
	{
		Caption = new CUIStatic();
		Caption->SetAutoDelete(true);
		CUIXmlInit::InitStatic(Xml, Node, 0, Caption);
		AttachChild(Caption);
	}

	xr_strconcat(Node, Path, ":hint");
	if (Xml.NavigateToNode(Node, 0))
	{
		auto* Hint = new CUIStatic();
		Hint->SetAutoDelete(true);
		CUIXmlInit::InitStatic(Xml, Node, 0, Hint);
		AttachChild(Hint);
	}

	if (Model)
	{
		// Optional fine shift of the figure inside the model widget (fraction of its size).
		Fvector2 ModelOffset;
		ModelOffset.x = Xml.ReadAttribFlt(Path, 0, "model_offset_x", 0.0f);
		ModelOffset.y = Xml.ReadAttribFlt(Path, 0, "model_offset_y", 0.0f);
		Model->SetIconOffset(ModelOffset);
	}

	RotationY = deg2rad(Xml.ReadAttribFlt(Path, 0, "rotation_y", 180.0f));
	InitialRotationY = RotationY;
	AutoRotateSpeed = deg2rad(Xml.ReadAttribFlt(Path, 0, "auto_rotate", 0.0f));
	DragRotateSpeed = deg2rad(Xml.ReadAttribFlt(Path, 0, "drag_rotate_speed", 1.2f));
	PreviewAnimation = Xml.ReadAttrib(Path, 0, "animation", "norm_idle_1");
	DefaultTorsoAnimation = Xml.ReadAttrib(Path, 0, "torso_animation", "norm_torso_0_idle_1");
	TorsoAnimation = DefaultTorsoAnimation;
	HeadAnimation = Xml.ReadAttrib(Path, 0, "head_animation", "head_idle_0");
	FallbackAnimation = Xml.ReadAttrib(Path, 0, "fallback_animation", "$editor");

	bLookAtCursor = Xml.ReadAttribBool(Path, 0, "look_at_cursor", true);
	LookBoneName = Xml.ReadAttrib(Path, 0, "look_bone", "bip01_head");
	LookAnchor.x = Xml.ReadAttribFlt(Path, 0, "look_anchor_x", 0.5f);
	LookAnchor.y = Xml.ReadAttribFlt(Path, 0, "look_anchor_y", 0.17f);
	LookYawLimit = deg2rad(Xml.ReadAttribFlt(Path, 0, "look_yaw_limit", 55.0f));
	LookPitchLimit = deg2rad(Xml.ReadAttribFlt(Path, 0, "look_pitch_limit", 24.0f));
	LookSpeed = Xml.ReadAttribFlt(Path, 0, "look_speed", 8.0f);
	LookDepth = Xml.ReadAttribFlt(Path, 0, "look_depth", 420.0f);

	HeadClickCenter.x = Xml.ReadAttribFlt(Path, 0, "head_click_x", HeadClickCenter.x);
	HeadClickCenter.y = Xml.ReadAttribFlt(Path, 0, "head_click_y", HeadClickCenter.y);
	HeadClickRadius.x = Xml.ReadAttribFlt(Path, 0, "head_click_rx", HeadClickRadius.x);
	HeadClickRadius.y = Xml.ReadAttribFlt(Path, 0, "head_click_ry", HeadClickRadius.y);
	HeadKickAngle = deg2rad(Xml.ReadAttribFlt(Path, 0, "head_kick_angle", 16.0f));
	HeadKickDuration = Xml.ReadAttribFlt(Path, 0, "head_kick_time", 0.5f);

	ApplyRotation();
	Show(false);
	return Model != nullptr;
}

void CUIActorPreviewWnd::RefreshVisual(bool Force)
{
	if (!Model)
		return;

	IRenderVisual* SourceVisual = nullptr;
	CObject* Entity = IsGameTypeSingle() ? Level().CurrentEntity() : Level().CurrentControlEntity();
	if (Entity)
		SourceVisual = Entity->Visual();

	shared_str NewName;
	if (SourceVisual)
		NewName = SourceVisual->getDebugName();

	if (!Force && NewName == VisualName && Model->GetVisual())
		return;

	VisualName = NewName;
	if (!SourceVisual)
	{
		Model->SetVisual(nullptr);
		return;
	}

	Model->SetVisual(SourceVisual);

	// Deterministic fit/centering: take the bounds from the neutral empty-hand idle pose,
	// before the look-at callback is attached (a turned head shifts the bounds).
	PlayMotion(DefaultTorsoAnimation);
	Model->FreezeBounds();

	AttachLookCallback();

	// Capture the neutral head orientation from the empty-hand idle pose. Weapon poses bring
	// their own head rotation (aim/attack tilt the head), which breaks the look-at angles.
	if (bLookAtCursor)
	{
		bHeadNeutralValid = false;
		bCaptureHeadNeutral = true;
		PlayMotion(DefaultTorsoAnimation);
		if (IKinematics* Kinematics = Model->GetVisual()->dcast_PKinematics())
		{
			Kinematics->CalculateBones_Invalidate();
			Kinematics->CalculateBones(true);
		}
		bCaptureHeadNeutral = false;
	}

	// The visual (and its animation blends) was recreated: restart the torso state.
	if (TorsoPhase != ETorsoPhase::Idle)
	{
		TorsoPhase = ETorsoPhase::Idle;
		TorsoBlend = nullptr;
		PendingTorsoSlot = SettledTorsoSlot;
	}
	TorsoAnimation = TorsoIdleName(SettledTorsoSlot);

	CloseMotions();

	bool Played = PlayMotion(PreviewAnimation);
	Played |= PlayMotion(TorsoAnimation);
	Played |= PlayMotion(HeadAnimation);

	if (!Played && !PlayMotion(FallbackAnimation))
	{
		Msg("! [actor preview] no animations for visual [%s]", NewName.c_str());
	}

	IdleVarietyBlend = nullptr;
	ScheduleIdleVariety();
}

void CUIActorPreviewWnd::AttachLookCallback()
{
	if (!bLookAtCursor || !Model || LookBoneName.size() == 0)
		return;

	IRenderVisual* Visual = Model->GetVisual();
	IKinematics* Kinematics = Visual ? Visual->dcast_PKinematics() : nullptr;
	if (!Kinematics)
		return;

	const u16 BoneId = Kinematics->LL_BoneID(LookBoneName);
	if (BoneId == BI_NONE)
		return;

	Kinematics->LL_GetBoneInstance(BoneId).set_callback(bctCustom, &CUIActorPreviewWnd::LookAtCursorCallback, this);
}

void CUIActorPreviewWnd::_BCL LookAtCursorCallback(CBoneInstance* Bone)
{
	auto* Self = static_cast<CUIActorPreviewWnd*>(Bone->callback_param());
	if (!Self)
		return;

	const Fvector Position = Bone->mTransform.c;

	if (Self->bCaptureHeadNeutral)
	{
		Self->HeadNeutral = Bone->mTransform;
		Self->bCaptureHeadNeutral = false;
		Self->bHeadNeutralValid = true;
	}

	if (Self->bHeadNeutralValid)
	{
		Fmatrix Rotation;
		Rotation.setXYZ(Self->LookPitch + Self->HeadKickPitch, Self->LookYaw + Self->HeadKickYaw, 0.0f);
		Bone->mTransform = Self->HeadNeutral;
		Bone->mTransform.mulA_43(Rotation);
		Bone->mTransform.c = Position;
		return;
	}

	Fmatrix Rotation;
	Rotation.setXYZ(Self->LookPitch + Self->HeadKickPitch, Self->LookYaw + Self->HeadKickYaw, 0.0f);
	Bone->mTransform.mulA_43(Rotation);
	Bone->mTransform.c = Position;
}

void CUIActorPreviewWnd::UpdateLookAt()
{
	if (!Model || !bLookAtCursor)
		return;

	Frect Rect;
	GetAbsoluteRect(Rect);

	const Fvector2 Cursor = GetUICursor().GetCursorPosition();
	if (!Rect.in(Cursor.x, Cursor.y))
	{
		// Outside the preview panel the character looks straight ahead.
		LookTargetYaw = 0.0f;
		LookTargetPitch = 0.0f;
		return;
	}

	const float CenterX = Rect.left + GetWidth() * LookAnchor.x;
	const float CenterY = Rect.top + GetHeight() * LookAnchor.y;

	float Yaw = atan2f(Cursor.x - CenterX, LookDepth);
	float Pitch = atan2f(Cursor.y - CenterY, LookDepth);

	Yaw = Yaw < -LookYawLimit ? -LookYawLimit : (Yaw > LookYawLimit ? LookYawLimit : Yaw);
	Pitch = Pitch < -LookPitchLimit ? -LookPitchLimit : (Pitch > LookPitchLimit ? LookPitchLimit : Pitch);

	// Looking down below the middle of the model reads wrong: keep the head level there.
	if (Cursor.y > Rect.top + GetHeight() * 0.5f)
		Pitch = 0.0f;

	// Bone-local axes: positive Y turns the head toward the viewer's right.
	LookTargetYaw = Yaw;
	LookTargetPitch = -Pitch;
}

void CUIActorPreviewWnd::UpdateLookSmoothing(float DeltaTime)
{
	if (!bLookAtCursor || DeltaTime <= 0.0f)
		return;

	const float Alpha = 1.0f - expf(-LookSpeed * DeltaTime);
	LookYaw += (LookTargetYaw - LookYaw) * Alpha;
	LookPitch += (LookTargetPitch - LookPitch) * Alpha;
}

bool CUIActorPreviewWnd::IsCursorOverHead()
{
	if (!Model)
		return false;

	IRenderVisual* Visual = Model->GetVisual();
	IKinematics* Kinematics = Visual ? Visual->dcast_PKinematics() : nullptr;
	if (!Kinematics)
		return false;

	const u16 HeadBone = Kinematics->LL_BoneID(LookBoneName);
	if (HeadBone == BI_NONE)
		return false;

	// The actual head bone projected to the screen (follows rotation, scale and pose changes).
	// HeadClickRadius.x is the hit radius as a fraction of the widget width.
	Fvector2 HeadUI;
	if (!Model->ModelToUI(Kinematics->LL_GetTransform(HeadBone).c, HeadUI))
		return false;

	const Fvector2 Cursor = GetUICursor().GetCursorPosition();
	const float Radius = GetWidth() * HeadClickRadius.x;
	const float Dx = Cursor.x - HeadUI.x;
	const float Dy = Cursor.y - HeadUI.y;
	return Dx * Dx + Dy * Dy <= Radius * Radius;
}

void CUIActorPreviewWnd::TriggerHeadKick()
{
	if (HeadKickTime > 0.0f)
		return;

	HeadKickTime = HeadKickDuration;

	// The same grunt the actor makes when hit, but four times quieter.
	static bool SoundsLoaded = false;
	static ref_sound PainSounds[3];
	if (!SoundsLoaded)
	{
		SoundsLoaded = true;
		for (u32 i = 0; i < 3; ++i)
		{
			string32 Name;
			xr_sprintf(Name, "actor\\pain%u", i + 1);
			PainSounds[i].create(Name, st_Effect, sg_SourceType);
		}
	}

	ref_sound& Sound = PainSounds[Random.randI(3)];
	Sound.play(nullptr, sm_2D);
	Sound.set_volume(0.25f);
}

void CUIActorPreviewWnd::UpdateHeadKick(float DeltaTime)
{
	if (HeadKickTime <= 0.0f)
	{
		HeadKickPitch = 0.0f;
		HeadKickYaw = 0.0f;
		return;
	}

	HeadKickTime -= DeltaTime;
	if (HeadKickTime <= 0.0f)
	{
		HeadKickTime = 0.0f;
		HeadKickPitch = 0.0f;
		HeadKickYaw = 0.0f;
		return;
	}

	const float T = HeadKickDuration - HeadKickTime;
	const float Envelope = expf(-T * 7.0f) * sinf(T * 24.0f) * (1.0f - HeadKickTime / HeadKickDuration);
	HeadKickPitch = HeadKickAngle * Envelope;
	HeadKickYaw = HeadKickAngle * 0.35f * Envelope;
}

shared_str CUIActorPreviewWnd::TorsoIdleName(u32 Slot) const
{
	if (Slot == 0)
		return DefaultTorsoAnimation;

	IKinematicsAnimated* Animated = nullptr;
	if (Model)
	{
		IRenderVisual* Visual = Model->GetVisual();
		Animated = Visual ? Visual->dcast_PKinematicsAnimated() : nullptr;
	}

	string64 Name;

	// Bolt (slot 6): the game shows the missile in the ready-to-throw state, the hand grips it.
	if (Slot == 6)
	{
		xr_sprintf(Name, "norm_torso_6_attack_1");
		if (Animated && Animated->ID_Cycle_Safe(Name))
			return shared_str(Name);
	}

	xr_sprintf(Name, "norm_torso_%u_idle_1", Slot);
	if (Animated && Animated->ID_Cycle_Safe(Name))
		return shared_str(Name);

	// Device/missile sets (detector, bolt) have no idle cycle. The actor animation code uses
	// aim_1 as the resting pose for those slots (STorsoWpn::moving[eIdle]), take the same one.
	xr_sprintf(Name, "norm_torso_%u_aim_1", Slot);
	if (Animated && Animated->ID_Cycle_Safe(Name))
		return shared_str(Name);

	xr_sprintf(Name, "norm_torso_%u_aim_0", Slot);
	if (Animated && Animated->ID_Cycle_Safe(Name))
		return shared_str(Name);

	return DefaultTorsoAnimation;
}

void CUIActorPreviewWnd::SetTorsoAnimation(const shared_str& Name)
{
	if (Name == TorsoAnimation)
		return;

	if (PlayMotion(Name))
	{
		TorsoAnimation = Name;
		return;
	}

	if (Name != DefaultTorsoAnimation && PlayMotion(DefaultTorsoAnimation))
		TorsoAnimation = DefaultTorsoAnimation;
}

bool CUIActorPreviewWnd::PlayMotionBlend(const shared_str& Name, CBlend** OutBlend)
{
	if (!Model || Name.size() == 0)
		return false;

	IRenderVisual* Visual = Model->GetVisual();
	IKinematicsAnimated* Animated = Visual ? Visual->dcast_PKinematicsAnimated() : nullptr;
	if (!Animated)
		return false;

	const MotionID Motion = Animated->ID_Cycle_Safe(Name);
	if (!Motion)
		return false;

	CBlend* Blend = Animated->PlayCycle(Motion, true);
	if (OutBlend)
		*OutBlend = Blend;

	TorsoAnimation = Name;
	return true;
}

bool CUIActorPreviewWnd::IsBlendFinished(const CBlend* Blend) const
{
	if (Blend == nullptr)
		return true;

	if (Blend->blend_state() == CBlend::eFREE_SLOT || !Blend->playing)
		return true;

	return Blend->timeCurrent >= Blend->GetEndTime() - 0.01f;
}

bool CUIActorPreviewWnd::IsTorsoTransitionFinished() const
{
	return IsBlendFinished(TorsoBlend);
}

void CUIActorPreviewWnd::ScheduleIdleVariety()
{
	IdleVarietyNextTime = Device.dwTimeGlobal + 5000 + Random.randI(6000);
}

void CUIActorPreviewWnd::StartIdleVariety()
{
	IRenderVisual* Visual = Model ? Model->GetVisual() : nullptr;
	IKinematicsAnimated* Animated = Visual ? Visual->dcast_PKinematicsAnimated() : nullptr;
	if (!Animated)
		return;

	// NPC waiting animations from stalker_scripts_animation.omf: idle_<slot>_idle_<0..4>.
	shared_str Names[5];
	u32 Count = 0;
	string64 Name;
	for (u32 i = 0; i < 5; ++i)
	{
		xr_sprintf(Name, "idle_%u_idle_%u", SettledTorsoSlot, i);
		if (Animated->ID_Cycle_Safe(Name))
			Names[Count++] = shared_str(Name);
	}

	if (Count == 0 || !PlayMotionBlend(Names[Random.randI(Count)], &IdleVarietyBlend))
	{
		IdleVarietyBlend = nullptr;
		ScheduleIdleVariety();
		return;
	}

	IdleVarietyStartTime = Device.dwTimeGlobal;
}

void CUIActorPreviewWnd::RestoreBaseAnimations()
{
	CloseMotions();
	PlayMotion(PreviewAnimation);
	PlayMotion(TorsoIdleName(SettledTorsoSlot));
	PlayMotion(HeadAnimation);
}

void CUIActorPreviewWnd::BeginTorsoSwitch(u32 NewSlot)
{
	PendingTorsoSlot = NewSlot;
	TorsoBlend = nullptr;
	IdleVarietyBlend = nullptr;

	if (AnimationOverride.size() != 0)
	{
		// A legs/head animation may have been overridden: bring those layers back before
		// the torso transition (the torso itself goes through holster/draw below).
		AnimationOverride = shared_str();
		PlayMotion(PreviewAnimation);
		PlayMotion(HeadAnimation);
	}
	else
	{
		AnimationOverride = shared_str();
	}

	if (SettledTorsoSlot != 0)
	{
		string64 Name;
		xr_sprintf(Name, "norm_torso_%u_holster_0", SettledTorsoSlot);
		if (PlayMotionBlend(Name, &TorsoBlend))
		{
			TorsoPhase = ETorsoPhase::Holster;
			return;
		}
	}

	StartTorsoDraw();
}

void CUIActorPreviewWnd::StartTorsoDraw()
{
	TorsoBlend = nullptr;

	if (PendingTorsoSlot != 0)
	{
		string64 Name;
		xr_sprintf(Name, "norm_torso_%u_draw_0", PendingTorsoSlot);
		if (PlayMotionBlend(Name, &TorsoBlend))
		{
			TorsoPhase = ETorsoPhase::Draw;
			return;
		}
	}

	FinishTorsoSwitch();
}

void CUIActorPreviewWnd::FinishTorsoSwitch()
{
	TorsoPhase = ETorsoPhase::Idle;
	TorsoBlend = nullptr;
	IdleVarietyBlend = nullptr;
	SettledTorsoSlot = PendingTorsoSlot;
	SetTorsoAnimation(TorsoIdleName(SettledTorsoSlot));
	ScheduleIdleVariety();
}

void CUIActorPreviewWnd::UpdateAttachment(CInventoryItem* Item)
{
	IRenderVisual* ItemVisual = Item != nullptr ? Item->object().Visual() : nullptr;
	CActor* Player = Actor();

	if (ItemVisual == nullptr || Player == nullptr)
	{
		Model->ClearAttachment();
		if (HeldItemVisual)
		{
			::Render->model_Delete(HeldItemVisual);
			HeldItemVisual = nullptr;
		}
		HeldItemSource = nullptr;
		return;
	}

	if (HeldItemSource != Item || HeldItemVisual == nullptr)
	{
		if (HeldItemVisual)
			::Render->model_Delete(HeldItemVisual);
		// Own copy: the live item visual is already used by the world render pass this frame,
		// its skin markers are set and add_Visual would skip it.
		HeldItemVisual = ::Render->model_Duplicate(ItemVisual);
		HeldItemSource = Item;

		// A fresh copy has identity bones until some cycle is played on it.
		if (IKinematicsAnimated* AnimatedItem = HeldItemVisual ? HeldItemVisual->dcast_PKinematicsAnimated() : nullptr)
		{
			MotionID Motion = AnimatedItem->ID_Cycle_Safe("idle");
			if (!Motion)
				Motion.set(0, 0);
			AnimatedItem->PlayCycle(Motion, false);
		}
	}

	if (HeldItemVisual)
	{
		// The item skeleton is not a part of the actor animation, advance its pose here.
		if (IKinematics* ItemKinematics = HeldItemVisual->dcast_PKinematics())
		{
			ItemKinematics->CalculateBones_Invalidate();
			ItemKinematics->CalculateBones(true);

			// Sync weapon addon bones (scope/silencer/launcher) with the current weapon state,
			// the same way CUI3DActorStatic::Draw3d (Hrust) does.
			if (CWeapon* Weapon = Item->cast_weapon())
			{
				auto ToggleAddonBone = [&](const char* BoneName, const bool bAttachable, const bool bAttached, const auto Status)
				{
					const u16 BoneId = ItemKinematics->LL_BoneID(BoneName);
					if (BoneId == BI_NONE)
						return;

					if (bAttachable)
						ItemKinematics->LL_SetBoneVisible(BoneId, bAttached, true);
					else if (Status == ALife::eAddonDisabled)
						ItemKinematics->LL_SetBoneVisible(BoneId, false, true);
				};

				ToggleAddonBone("wpn_scope", Weapon->ScopeAttachable(), Weapon->IsScopeAttached(), Weapon->get_ScopeStatus());
				ToggleAddonBone("wpn_silencer", Weapon->SilencerAttachable(), Weapon->IsSilencerAttached(), Weapon->get_SilencerStatus());
				ToggleAddonBone("wpn_launcher", Weapon->GrenadeLauncherAttachable(), Weapon->IsGrenadeLauncherAttached(), Weapon->get_GrenadeLauncherStatus());
			}
		}
	}

	// Weapons/devices are attached to the preview skeleton bones directly: the world actor body may
	// be in another pose (first person view), so its item transform does not match this model.
	Fmatrix Local;
	bool HasLocalTransform = false;

	IKinematics* Kinematics = Model->GetVisual()->dcast_PKinematics();
	u16 BoneLeft = BI_NONE, BoneRight = BI_NONE, BoneRight2 = BI_NONE;
	if (Kinematics)
		Player->g_WeaponBones(BoneLeft, BoneRight, BoneRight2);

	Fvector DebugLeft{}, DebugRight{};
	auto BuildHandMatrix = [&](bool bOneHanded) -> bool
	{
		if (!Kinematics)
			return false;

		const u16 LeftBone = bOneHanded ? BoneRight2 : BoneLeft;
		if (LeftBone == BI_NONE || BoneRight == BI_NONE)
			return false;

		Kinematics->CalculateBones_Invalidate();
		Kinematics->CalculateBones(true);

		const Fmatrix& Left = Kinematics->LL_GetTransform(LeftBone);
		const Fmatrix& Right = Kinematics->LL_GetTransform(BoneRight);

		Fvector Direction, AxisR, AxisN;
		Direction.sub(Left.c, Right.c);
		if (Direction.magnitude() <= EPS)
			return false;

		Direction.normalize();
		AxisR.crossproduct(Right.j, Direction);
		AxisR.normalize();
		AxisN.crossproduct(Direction, AxisR);
		AxisN.normalize();
		Local.set(AxisR, AxisN, Direction, Right.c);
		DebugLeft = Left.c;
		DebugRight = Right.c;
		return true;
	};

	if (CWeapon* Weapon = Item->cast_weapon())
	{
		if (BuildHandMatrix(Weapon->HandDependence() == hd1Hand))
		{
			Fmatrix Base = Local;
			Local.mul(Base, Weapon->m_ActiveOffset.GetXFORM());
			HasLocalTransform = true;
		}
	}
	else if (Item->cast_missile() != nullptr)
	{
		// CMissile::UpdateXForm: a one-handed pair (boneR2), then the attach offset.
		if (BuildHandMatrix(true))
		{
			Fmatrix Base = Local;
			Local.mul(Base, Item->cast_attachable_item()->offset());
			HasLocalTransform = true;
		}
	}
	else if (CAttachableItem* Attachable = Item->cast_attachable_item())
	{
		// Detectors and other hand devices: attach_bone_name from config + attach offset.
		const shared_str BoneName = Attachable->bone_name();
		if (BoneName.size() > 0 && Kinematics)
		{
			const u16 BoneId = Kinematics->LL_BoneID(BoneName);
			if (BoneId != BI_NONE)
			{
				Kinematics->CalculateBones_Invalidate();
				Kinematics->CalculateBones(true);

				Fmatrix Base = Kinematics->LL_GetTransform(BoneId);
				Local.mul(Base, Attachable->offset());
				HasLocalTransform = true;
			}
		}
	}

	if (!HasLocalTransform)
	{
		Fmatrix ActorInverse = Player->XFORM();
		ActorInverse.invert();
		Local.mul(ActorInverse, Item->object().XFORM());
	}

	Model->SetAttachment(HeldItemVisual, Local);

	static shared_str DebugLastItem;
	static u32 DebugNextTime = 0;
	const shared_str CurSection = Item->object().cNameSect();
	if (CurSection != DebugLastItem || Device.dwTimeGlobal >= DebugNextTime)
	{
		DebugLastItem = CurSection;
		DebugNextTime = Device.dwTimeGlobal + 1500;
		CAttachableItem* Attachable = Item->cast_attachable_item();
		Msg("### [preview] item [%s]: weapon=%d missile=%d attachbone=[%s] boneid=%d local=(%.3f %.3f %.3f) has=%d left=(%.3f %.3f %.3f) right=(%.3f %.3f %.3f)",
			CurSection.c_str(), Item->cast_weapon() != nullptr ? 1 : 0, Item->cast_missile() != nullptr ? 1 : 0,
			Attachable ? Attachable->bone_name().c_str() : "", Attachable ? int(Attachable->bone_id()) : -1,
			Local.c.x, Local.c.y, Local.c.z, int(HasLocalTransform),
			DebugLeft.x, DebugLeft.y, DebugLeft.z, DebugRight.x, DebugRight.y, DebugRight.z);
	}
}

void CUIActorPreviewWnd::RefreshHeldItem()
{
	if (!Model || !Model->GetVisual())
		return;

	CActor* Player = Actor();
	CInventoryItem* Item = Player ? Player->inventory().ActiveItem() : nullptr;

	if (Item != nullptr)
	{
		// Consumables with use animations (medkits, food, drinks and so on) are not shown.
		if (Item->cast_eatable_item() != nullptr || pSettings->line_exist(Item->object().cNameSect(), "animator_sect"))
			Item = nullptr;
	}

	u32 DesiredSlot = 0;
	if (Item != nullptr)
	{
		if (CHudItem* HudItem = Item->cast_hud_item())
			DesiredSlot = HudItem->animation_slot();
	}

	// A detector / hand device attached in HUD (left hand) is not the active item.
	if (CInventoryItem* HandDevice = FindHandDeviceItem())
	{
		if (CHudItem* HudDevice = HandDevice->cast_hud_item())
			DesiredSlot = HudDevice->animation_slot();
	}

	if (TorsoPhase == ETorsoPhase::Idle)
	{
		if (DesiredSlot != SettledTorsoSlot)
			BeginTorsoSwitch(DesiredSlot);
	}
	else if (DesiredSlot != PendingTorsoSlot)
	{
		// The player changed the item again while the switch animation is playing.
		if (DesiredSlot == SettledTorsoSlot)
		{
			// Switched back to the pose we are leaving: cancel and settle where we started.
			PendingTorsoSlot = DesiredSlot;
			FinishTorsoSwitch();
		}
		else
		{
			PendingTorsoSlot = DesiredSlot;
			if (TorsoPhase == ETorsoPhase::Draw)
				StartTorsoDraw();
		}
	}

	if (TorsoPhase != ETorsoPhase::Idle && IsTorsoTransitionFinished())
	{
		if (TorsoPhase == ETorsoPhase::Holster)
			StartTorsoDraw();
		else
			FinishTorsoSwitch();
	}

	// NPC waiting animations (stalker_scripts_animation.omf): idle_<slot>_idle_<0..4>.
	// Every few seconds swap the idle pose for one of them and then go back.
	if (TorsoPhase == ETorsoPhase::Idle && AnimationOverride.size() == 0)
	{
		if (IdleVarietyBlend != nullptr)
		{
			// The NPC waiting motions are loops, so timeCurrent never reaches the end:
			// cap the show time and go back to the normal idle pose.
			const bool bVarietyTimeout = Device.dwTimeGlobal - IdleVarietyStartTime > 4000;
			if (IsBlendFinished(IdleVarietyBlend) || bVarietyTimeout)
			{
				IdleVarietyBlend = nullptr;
				SetTorsoAnimation(TorsoIdleName(SettledTorsoSlot));
				ScheduleIdleVariety();
			}
		}
		else if (Device.dwTimeGlobal >= IdleVarietyNextTime)
		{
			StartIdleVariety();
		}
	}

	CInventoryItem* DisplayItem = Item;
	if (TorsoPhase == ETorsoPhase::Holster)
		DisplayItem = ShownItem;

	UpdateAttachment(DisplayItem);

	if (TorsoPhase == ETorsoPhase::Idle)
		ShownItem = Item;
}

void CUIActorPreviewWnd::CloseMotions()
{
	if (!Model)
		return;

	IRenderVisual* Visual = Model->GetVisual();
	IKinematicsAnimated* Animated = Visual ? Visual->dcast_PKinematicsAnimated() : nullptr;
	if (!Animated)
		return;

	for (u16 Part = 0; Part < MAX_PARTS; ++Part)
		Animated->LL_CloseCycle(Part, 1);
}

bool CUIActorPreviewWnd::PlayMotion(const shared_str& Name)
{
	if (!Model || Name.size() == 0)
		return false;

	IRenderVisual* Visual = Model->GetVisual();
	IKinematicsAnimated* Animated = Visual ? Visual->dcast_PKinematicsAnimated() : nullptr;
	if (!Animated)
		return false;

	const MotionID Motion = Animated->ID_Cycle_Safe(Name);
	if (!Motion)
		return false;

	Animated->PlayCycle(Motion, true);
	return true;
}

void CUIActorPreviewWnd::ApplyRotation()
{
	if (Model)
		Model->SetXYZ(0.0f, RotationY, 0.0f);
}

void CUIActorPreviewWnd::ResetView()
{
	RotationY = InitialRotationY;
	ApplyRotation();

	// Forget the look-at angles from the previous time the tab was open: otherwise the head
	// keeps its old turn (the smoothing only starts from a fresh DeltaTime).
	LookYaw = 0.0f;
	LookPitch = 0.0f;
	LookTargetYaw = 0.0f;
	LookTargetPitch = 0.0f;

	HeadKickTime = 0.0f;
	HeadKickPitch = 0.0f;
	HeadKickYaw = 0.0f;

	LastTickTime = 0;
}

void CUIActorPreviewWnd::SetCaptionText(const char* Text)
{
	if (Caption && Text && Text[0])
		Caption->SetTextST(Text);
}

CInventoryItem* CUIActorPreviewWnd::FindHandDeviceItem()
{
	if (g_player_hud == nullptr)
		return nullptr;

	for (u16 i = 0; i < 2; ++i)
	{
		attachable_hud_item* Attached = g_player_hud->attached_item(i);
		if (Attached == nullptr || Attached->m_parent_hud_item == nullptr)
			continue;

		CHudItem* HudItem = Attached->m_parent_hud_item;
		if (HudItem->cast_custom_device() != nullptr)
			return HudItem->object().cast_inventory_item();
	}

	return nullptr;
}

void CUIActorPreviewWnd::UpdateHandDevice()
{
	if (Model == nullptr)
		return;

	CInventoryItem* DeviceItem = FindHandDeviceItem();
	IRenderVisual* Source = DeviceItem != nullptr ? DeviceItem->object().Visual() : nullptr;

	if (Source == nullptr)
	{
		Model->ClearAttachment(2);
		if (DeviceVisual)
		{
			::Render->model_Delete(DeviceVisual);
			DeviceVisual = nullptr;
		}
		DeviceSource = nullptr;
		return;
	}

	if (DeviceSource != DeviceItem || DeviceVisual == nullptr)
	{
		if (DeviceVisual)
			::Render->model_Delete(DeviceVisual);
		DeviceVisual = ::Render->model_Duplicate(Source);
		DeviceSource = DeviceItem;

		if (IKinematicsAnimated* AnimatedItem = DeviceVisual ? DeviceVisual->dcast_PKinematicsAnimated() : nullptr)
		{
			MotionID Motion = AnimatedItem->ID_Cycle_Safe("idle");
			if (!Motion)
				Motion.set(0, 0);
			AnimatedItem->PlayCycle(Motion, false);
		}
	}

	if (DeviceVisual)
	{
		if (IKinematics* ItemKinematics = DeviceVisual->dcast_PKinematics())
		{
			ItemKinematics->CalculateBones_Invalidate();
			ItemKinematics->CalculateBones(true);
		}
	}

	IKinematics* Kinematics = Model->GetVisual() != nullptr ? Model->GetVisual()->dcast_PKinematics() : nullptr;
	CAttachableItem* Attachable = DeviceItem->cast_attachable_item();
	if (Kinematics == nullptr || Attachable == nullptr)
		return;

	const shared_str BoneName = Attachable->bone_name();
	if (BoneName.size() == 0)
		return;

	const u16 BoneId = Kinematics->LL_BoneID(BoneName);
	if (BoneId == BI_NONE)
		return;

	Fmatrix Local;
	Local.mul(Kinematics->LL_GetTransform(BoneId), Attachable->offset());
	Model->SetAttachment(2, DeviceVisual, Local);
}

void CUIActorPreviewWnd::UpdateTorch()
{
	if (Model == nullptr)
		return;

	CActor* Player = Actor();
	CInventoryItem* TorchItem = Player != nullptr ? Player->inventory().ItemFromSlot(TORCH_SLOT) : nullptr;
	CTorch* Torch = TorchItem != nullptr ? TorchItem->cast_torch() : nullptr;
	// The torch is switched off while the inventory is open (IsSwitched() == false),
	// so show it whenever it is in the torch slot (Hrust's m_bInventoryDraw3D analogue).
	IRenderVisual* Source = Torch != nullptr ? TorchItem->object().Visual() : nullptr;

	static u32 TorchLogTime = 0;
	if (Device.dwTimeGlobal >= TorchLogTime)
	{
		TorchLogTime = Device.dwTimeGlobal + 1500;
		Msg("### [preview] torch: item=%p torch=%p switched=%d visual=%p", TorchItem, Torch,
			Torch != nullptr ? int(Torch->IsSwitched()) : -1, Source);
	}

	if (Source == nullptr)
	{
		Model->ClearAttachment(1);
		if (TorchVisual)
		{
			::Render->model_Delete(TorchVisual);
			TorchVisual = nullptr;
		}
		TorchSource = nullptr;
		return;
	}

	if (TorchSource != TorchItem || TorchVisual == nullptr)
	{
		if (TorchVisual)
			::Render->model_Delete(TorchVisual);
		TorchVisual = ::Render->model_Duplicate(Source);
		TorchSource = TorchItem;

		if (IKinematicsAnimated* AnimatedItem = TorchVisual ? TorchVisual->dcast_PKinematicsAnimated() : nullptr)
		{
			MotionID Motion = AnimatedItem->ID_Cycle_Safe("idle");
			if (!Motion)
				Motion.set(0, 0);
			AnimatedItem->PlayCycle(Motion, false);
		}
	}

	if (TorchVisual)
	{
		if (IKinematics* ItemKinematics = TorchVisual->dcast_PKinematics())
		{
			ItemKinematics->CalculateBones_Invalidate();
			ItemKinematics->CalculateBones(true);
		}
	}

	IKinematics* Body = Model->GetVisual() != nullptr ? Model->GetVisual()->dcast_PKinematics() : nullptr;
	if (Body == nullptr)
		return;

	const u16 HeadBone = Body->LL_BoneID("bip01_head");
	if (HeadBone == BI_NONE)
		return;

	Fmatrix Local;
	Local.mul(Body->LL_GetTransform(HeadBone), Torch->offset());
	Model->SetAttachment(1, TorchVisual, Local);

	static u32 TorchLogTime2 = 0;
	if (Device.dwTimeGlobal >= TorchLogTime2)
	{
		TorchLogTime2 = Device.dwTimeGlobal + 1500;
		Msg("### [preview] torch attached: bone=%u local=(%.3f %.3f %.3f)", HeadBone, Local.c.x, Local.c.y, Local.c.z);
	}
}

void CUIActorPreviewWnd::Tick()
{
	if (!Model || !IsShown())
		return;

	const u32 Now = Device.dwTimeGlobal;
	const u32 Elapsed = LastTickTime != 0 ? Now - LastTickTime : 0;
	LastTickTime = Now;
	const float DeltaTime = (Elapsed > 0 && Elapsed < 250) ? float(Elapsed) / 1000.0f : 0.0f;

	if (AutoRotateSpeed != 0.0f && !Model->IsCaptMoving() && DeltaTime > 0.0f)
	{
		RotationY += AutoRotateSpeed * DeltaTime;
		ApplyRotation();
	}

	if (bLookAtCursor)
	{
		UpdateLookAt();
		UpdateLookSmoothing(DeltaTime);
	}

	UpdateHeadKick(DeltaTime);
	RefreshHeldItem();

	// With frozen fit bounds Draw no longer calls GetModelBounds (and so CalculateBones):
	// advance the preview skeleton explicitly, otherwise the animation freezes once the item is holstered.
	if (IRenderVisual* Visual = Model->GetVisual())
	{
		if (IKinematics* Kinematics = Visual->dcast_PKinematics())
		{
			Kinematics->CalculateBones_Invalidate();
			Kinematics->CalculateBones(true);
		}
	}

	UpdateTorch();
	UpdateHandDevice();
}

void CUIActorPreviewWnd::Show(bool status)
{
	inherited::Show(status);

	if (!status && Model && Model->IsCaptMoving())
	{
		Model->SetCaptMoving(false);
		if (GetParent())
			GetParent()->SetCapture(this, false);
	}
}

bool CUIActorPreviewWnd::OnMouseAction(float x, float y, EUIMessages mouseAction)
{
	if (Model && Model->GetVisual())
	{
		if (mouseAction == WINDOW_LBUTTON_UP)
		{
			if (Model->IsCaptMoving())
			{
				Model->SetCaptMoving(false);
				if (GetParent())
					GetParent()->SetCapture(this, false);
			}
		}
		else if (mouseAction == WINDOW_LBUTTON_DOWN)
		{
			if (Model->CursorOverWindow())
			{
				if (IsCursorOverHead())
					TriggerHeadKick();

				Model->SetCaptMoving(true);
				// Capture mouse so the drag continues outside the panel and,
				// more important, the button release is received there too.
				if (GetParent())
					GetParent()->SetCapture(this, true);
			}
		}
		else if (Model->IsCaptMoving())
		{
			const Fvector2 Delta = GetUICursor().GetCursorPositionDelta();
			RotationY += Delta.x * DragRotateSpeed;
			ApplyRotation();
		}
	}

	return inherited::OnMouseAction(x, y, mouseAction);
}

// ---------------------------------------------------------------------------
// ImGui adjuster: live attachment / look / view tuning + attachment axes gizmo.
// ---------------------------------------------------------------------------
void RenderActorPreviewAdjust()
{
	if (g_ActorPreviewWnd != nullptr && g_ActorPreviewWnd->IsShown())
		g_ActorPreviewWnd->RenderAdjust();
}

void CUIActorPreviewWnd::RenderAdjust()
{
	ImGui::SetNextWindowSize(ImVec2(430.0f, 860.0f), ImGuiCond_FirstUseEver);
	if (!ImGui::Begin("Actor Preview Adjust"))
	{
		ImGui::End();
		return;
	}

	ImGui::Text("Visual: %s", VisualName.c_str() ? VisualName.c_str() : "-");
	ImGui::Text("Torso slot: settled %u, pending %u, phase %d%s", SettledTorsoSlot, PendingTorsoSlot, int(TorsoPhase),
		IdleVarietyBlend != nullptr ? ", idle variety" : "");

	CActor* Player = Actor();
	CInventoryItem* Item = Player ? Player->inventory().ActiveItem() : nullptr;
	ImGui::Text("Active item: %s", Item != nullptr ? Item->object().cNameSect().c_str() : "-");

	ImGui::SeparatorText("Attachment (live)");
	if (Item != nullptr)
	{
		if (CWeapon* Weapon = Item->cast_weapon())
		{
			ImGui::DragFloat3("position (weapon)", &Weapon->m_ActiveOffset.StrapPosition.x, 0.001f, -1.0f, 1.0f, "%.3f");
			ImGui::DragFloat3("orientation (weapon)", &Weapon->m_ActiveOffset.StrapRotation.x, 0.05f, -360.0f, 360.0f, "%.1f");
		}
		if (CAttachableItem* Attachable = Item->cast_attachable_item())
		{
			ImGui::DragFloat3("attach position", &Attachable->m_offset_position.x, 0.001f, -1.0f, 1.0f, "%.3f");
			ImGui::DragFloat3("attach rotation", &Attachable->m_offset_rotation.x, 0.01f, -6.3f, 6.3f, "%.3f");
		}
	}
	else
	{
		ImGui::TextDisabled("Take an item to the active slot to tune its attachment.");
	}

	ImGui::SeparatorText("Look at");
	float YawDeg = rad2deg(LookYawLimit);
	float PitchDeg = rad2deg(LookPitchLimit);
	if (ImGui::SliderFloat("yaw limit", &YawDeg, 0.0f, 89.0f, "%.1f deg"))
		LookYawLimit = deg2rad(YawDeg);
	if (ImGui::SliderFloat("pitch limit", &PitchDeg, 0.0f, 60.0f, "%.1f deg"))
		LookPitchLimit = deg2rad(PitchDeg);
	ImGui::SliderFloat("speed", &LookSpeed, 0.5f, 30.0f, "%.1f");
	ImGui::SliderFloat("depth", &LookDepth, 50.0f, 1500.0f, "%.0f");
	ImGui::DragFloat2("anchor", &LookAnchor.x, 0.005f, 0.0f, 1.0f, "%.3f");

	ImGui::SeparatorText("View");
	float RotationDeg = rad2deg(RotationY);
	if (ImGui::SliderFloat("rotation", &RotationDeg, -180.0f, 180.0f, "%.1f deg"))
	{
		RotationY = deg2rad(RotationDeg);
		ApplyRotation();
	}
	if (ImGui::Checkbox("look at cursor", &bLookAtCursor))
		AttachLookCallback();

	ImGui::SeparatorText("Animations");
	if (IRenderVisual* AnimVisual = Model != nullptr ? Model->GetVisual() : nullptr)
	{
		IKinematicsAnimated* Animated = AnimVisual->dcast_PKinematicsAnimated();
		if (Animated != nullptr)
		{
			if (ImGui::Button("Reset to idle"))
			{
				AnimationOverride = shared_str();
				IdleVarietyBlend = nullptr;
				RestoreBaseAnimations();
				ScheduleIdleVariety();
			}
			ImGui::SameLine();
			ImGui::Text("override: %s", AnimationOverride.size() != 0 ? AnimationOverride.c_str() : "-");

			static char AnimFilter[64] = "";
			ImGui::InputTextWithHint("##animfilter", "filter, e.g. norm_torso_8_", AnimFilter, sizeof(AnimFilter));

			const u16 PartIds[3] = {Animated->LL_PartID("legs"), Animated->LL_PartID("torso"), Animated->LL_PartID("head")};
			const char* PartNames[3] = {"legs", "torso", "head"};

			if (ImGui::BeginTabBar("##animports"))
			{
				for (int PartIndex = 0; PartIndex < 3; ++PartIndex)
				{
					if (!ImGui::BeginTabItem(PartNames[PartIndex]))
						continue;

					char ListId[32];
					xr_sprintf(ListId, "##animlist_%s", PartNames[PartIndex]);
					if (ImGui::BeginListBox(ListId, ImVec2(0.0f, 220.0f)))
					{
						for (u16 Slot = 0; Slot < Animated->LL_MotionsSlotCount(); ++Slot)
						{
							shared_motions& Motions = const_cast<shared_motions&>(Animated->LL_MotionsSlot(Slot));
							accel_map* Cycles = Motions.cycle();
							if (Cycles == nullptr)
								continue;

							for (accel_map::const_iterator It = Cycles->begin(); It != Cycles->end(); ++It)
							{
								const char* Name = It->first.c_str();
								if (AnimFilter[0] != 0 && strstr(Name, AnimFilter) == nullptr)
									continue;

								MotionID Motion;
								Motion.set(Slot, It->second);
								const CMotionDef* Def = Animated->LL_GetMotionDef(Motion);
								if (Def == nullptr || Def->bone_or_part != PartIds[PartIndex])
									continue;

								ImGui::PushID(int(Slot) * 100000 + int(It->second));
								if (ImGui::Selectable(Name))
								{
									PlayMotion(shared_str(Name));
									AnimationOverride = Name;
									IdleVarietyBlend = nullptr;
								}
								ImGui::PopID();
							}
						}
						ImGui::EndListBox();
					}
					ImGui::EndTabItem();
				}
				ImGui::EndTabBar();
			}
		}
	}

	// Attachment frame gizmo: X red / Y green / Z blue, projected through the model-view matrix.
	if (Model != nullptr && Model->GetVisual() != nullptr)
	{
		const Fmatrix& L = Model->GetAttachmentTransform();
		Fvector2 OriginUI;
		if (Model->ModelToUI(L.c, OriginUI))
		{
			const float ScaleX = float(Device.TargetWidth) / UI_BASE_WIDTH;
			const float ScaleY = float(Device.TargetHeight) / UI_BASE_HEIGHT;
			auto ToPixel = [&](const Fvector2& P)
			{
				return ImVec2(P.x * ScaleX, P.y * ScaleY);
			};

			ImDrawList* DrawList = ImGui::GetForegroundDrawList();
			const Fvector Axes[3] = {L.i, L.j, L.k};
			const ImU32 Colors[3] = {IM_COL32(255, 60, 60, 255), IM_COL32(60, 255, 60, 255), IM_COL32(80, 130, 255, 255)};
			const float Length = 0.12f;

			for (int Axis = 0; Axis < 3; ++Axis)
			{
				Fvector End = L.c;
				End.x += Axes[Axis].x * Length;
				End.y += Axes[Axis].y * Length;
				End.z += Axes[Axis].z * Length;

				Fvector2 EndUI;
				if (Model->ModelToUI(End, EndUI))
					DrawList->AddLine(ToPixel(OriginUI), ToPixel(EndUI), Colors[Axis], 2.0f);
			}
			DrawList->AddCircleFilled(ToPixel(OriginUI), 3.0f, IM_COL32(255, 255, 0, 255));
		}
	}

	ImGui::End();
}
