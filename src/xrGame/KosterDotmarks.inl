#include "../xrScripts/script_engine.h"
#include "../xrEngine/xr_level_controller.h"
#include "../xrEngine/string_table.h"
#include "InventoryBox.h"

extern bool g_koster_dotmarks_enabled;
extern bool g_koster_dotmarks_distance;
extern bool g_bDisableAllInput;
namespace KosterDM
{
constexpr u16 none = u16(-1);
constexpr u32 holdMs = 800;
struct Target
{
	u16 id = none;
	u32 since = 0;
	bool direct = false, edible = false, ready = false;
	Fvector point{};
	float range = 0;
	shared_str name, action;
};
struct Press
{
	u16 id = none;
	int key = -1;
	bool gamepad = false, released = false, consume = false, waiting = false;
	u32 start = 0;
	shared_str section;
};
static Target target;
static Press press;
static u32 rendererFrame = 0;
static bool rendererReady = false;
static bool Enabled()
{
	return g_koster_dotmarks_enabled && IsGameTypeSingle() && g_actor && g_actor->g_Alive() &&
		   Level().CurrentViewEntity() == g_actor && !g_actor->Holder() && !g_actor->input_external_handler_installed() &&
		   !g_bDisableAllInput && !Device.Paused() && CurrentGameUI() && !CurrentGameUI()->TopInputReceiver() &&
		   CurrentGameUI()->GameIndicatorsShown();
}
void Reset()
{
	target = {};
	press = {};
	rendererReady = false;
}
bool ReplacesHint()
{
	return rendererReady && Device.dwFrame - rendererFrame < 4 && Enabled() && target.id != none &&
		   g_actor->ObjectWeLookingAt() && g_actor->ObjectWeLookingAt()->ID() == target.id;
}
bool Begin(int key, bool gamepad)
{
	if (key < 0 || !ReplacesHint() || !target.direct || !target.edible)
	{
		return false;
	}
	auto object = HUD().GetCurrentRayPick().RQ.O;
	if (!object || object->ID() != target.id || object->getDestroy() || object->H_Parent())
	{
		return false;
	}
	if (press.id != none)
	{
		return true;
	}
	press.id = target.id;
	press.start = Device.dwTimeGlobal;
	press.key = key;
	press.gamepad = gamepad;
	press.section = object->cNameSect();
	return true;
}
void Release(int key, bool gamepad)
{
	if (press.id != none && press.key == key && press.gamepad == gamepad && !press.released)
	{
		press.released = true;
		press.consume = Device.dwTimeGlobal - press.start >= holdMs;
	}
}
// The ray selects the object. Its geometry determines the label position.
static Fvector LabelAnchor(CGameObject& obj, const Fvector& hit, bool item, bool box)
{
	if (!obj.Visual()) return hit;
	Fvector center;
	obj.BoundingBox().getcenter(center);
	obj.XFORM().transform_tiny(center);
	if (item || box) return center;

	auto* skeleton = obj.Visual()->dcast_PKinematics();
	if (!skeleton) return center;
	if (obj.cast_stalker())
	{
		u16 waist = skeleton->LL_BoneID("bip01_spine");
		if (waist == none) waist = skeleton->LL_BoneID("bip01_pelvis");
		if (waist != none)
			obj.XFORM().transform_tiny(center, skeleton->LL_GetTransform(waist).c);
		return center;
	}

	const u16 door = skeleton->LL_BoneID("door");
	const char* visual = obj.cNameVisual().c_str();
	if (door == none && !(visual && (strstr(visual, "door") || strstr(visual, "dver"))))
		return center;
	for (const char* name : {"door_handle", "handle", "door_knob", "knob", "ruchka", "door_ruchka"})
	{
		const u16 id = skeleton->LL_BoneID(name);
		if (id == none) continue;
		obj.XFORM().transform_tiny(center, skeleton->LL_GetTransform(id).c);
		return center;
	}
	if (door != none)
	{
		// ph_door uses the door joint as hinge. Follow the moving leaf towards its free edge.
		Fmatrix leaf, bounds, world;
		leaf.mul_43(obj.XFORM(), skeleton->LL_GetTransform(door));
		skeleton->LL_GetBox(door).xform_get(bounds);
		world.mul_43(leaf, bounds);
		Fvector offset;
		offset.sub(world.c, leaf.c);
		offset.y = 0.f;
		const float radius = offset.magnitude();
		if (radius > 0.15f && radius < 1.5f)
		{
			center.mad(world.c, offset, 0.76f);
			return center;
		}
	}
	// Some single-mesh doors have their origin at the hinge.
	Fvector offset;
	offset.sub(center, obj.Position());
	offset.y = 0.f;
	const float radius = offset.magnitude();
	if (radius > 0.15f && radius < 1.5f) center.mad(offset, 0.76f);
	return center;
}

bool Update(CActor* actor, const SPickParam& aim, CGameObject* obj, CInventoryItem* item, CInventoryItem* direct, bool eligible, bool box)
{
	if (actor != g_actor)
	{
		return false;
	}
	if (!Enabled())
	{
		target = {};
		press = {};
		return false;
	}
	u32 now = Device.dwTimeGlobal;
	if (press.waiting)
	{
		auto owned = Level().Objects.net_Find(press.id);
		if (!owned || owned->getDestroy() || owned->cNameSect() != press.section || now - press.start > 2000)
		{
			press = {};
		}
		else if (owned->H_Parent() == actor)
		{
			press = {};
			target = {};
			auto go = owned->cast_game_object();
			auto food = go ? go->cast_inventory_item() : nullptr;
			if (food && food->cast_eatable_item())
			{
				actor->inventory().Eat(food);
			}
			return false;
		}
		else if (owned->H_Parent())
		{
			press = {};
		}
	}
	const auto& action = actor->GetDefaultActionForObject();
	bool inReach = obj && actor->ObjectWeLookingAt() == obj;
	if (!obj || obj == actor || obj->H_Parent() || aim.RQ.range > 5.f || aim.RQ.range <= 0 ||
		(item ? !eligible : (!inReach || (!action.size() && !box))))
	{
		target = {};
		if (!press.waiting)
		{
			press = {};
		}
		return false;
	}
	if (target.id != obj->ID())
	{
		target = {};
		target.id = obj->ID();
		target.since = now;
	}
	target.point = LabelAnchor(*obj, aim.HitPosition, item != nullptr, obj->cast_inventory_box() != nullptr);
	target.range = aim.RQ.range;
	target.direct = direct != nullptr;
	target.edible = direct && direct->cast_eatable_item();
	target.ready = target.direct || (!item && inReach);
	target.name = item ? item->NameItem() : nullptr;
	target.action = nullptr;
	if (!item && action.size())
	{
		target.action = g_pStringTable->FormatObjectHint(action);
	}
	if (!item && !target.action.size() && box)
	{
		target.name = g_pStringTable->translate("koster_dm_kind_box");
	}
	if (press.id == none || press.waiting)
	{
		return false;
	}
	if (press.id != target.id || !target.edible || press.section != obj->cNameSect() || now - press.start > 3000)
	{
		press = {};
		return false;
	}
	if (!press.released && now - press.start < holdMs)
	{
		return false;
	}
	// A UI focus change can swallow the release event.
	if (!press.released && !(press.gamepad ? pInput->iGetAsyncGamepadKeyState(press.key) : pInput->iGetAsyncKeyState(press.key)))
	{
		press = {};
		return false;
	}
	if (!press.released || press.consume)
	{
		press.waiting = true;
		press.start = now;
	}
	else
	{
		press = {};
	}
	return true;
}
} // namespace KosterDM
// HUD snapshot. No game object pointers survive in Lua.
luabind::object koster_dot_target()
{
	using namespace KosterDM;
	auto L = ai().script_engine().lua();
	rendererFrame = Device.dwFrame;
	rendererReady = true;
	if (target.id == none || !Enabled())
	{
		return luabind::object();
	}
	const auto& ray = HUD().GetCurrentRayPick();
	if (!ray.RQ.O || ray.RQ.O->ID() != target.id || ray.RQ.O->getDestroy())
	{
		return luabind::object();
	}
	bool holding = press.id == target.id && !press.waiting;
	u32 elapsed = Device.dwTimeGlobal - target.since;
	if (!holding && elapsed < (target.ready ? 100u : 1000u))
	{
		return luabind::object();
	}
	auto result = luabind::newtable(L);
	result["id"] = int(target.id);
	result["point"] = target.point;
	result["range"] = target.range;
	result["distance"] = g_koster_dotmarks_distance;
	result["ready"] = target.ready;
	result["edible"] = target.edible;
	result["direct"] = target.direct;
	result["name"] = target.name.size() ? target.name.c_str() : "";
	// Action hints are templates with $$ACTION_...$$ bindings. The string table stores
	// them as UTF-8, while item names and koster_dm_* strings stay CP1251. Lua joins
	// both in one prompt, so hand it CP1251 like every other field.
	const xr_string Action = target.action.size() ? Platform::UTF8_to_CP1251(xr_string(target.action.c_str())) : xr_string();
	result["action"] = Action.c_str();
	result["progress"] = holding ? int((Device.dwTimeGlobal - press.start) * 100 / holdMs) : -1;
	if (target.ready && !target.action.size())
	{
		string256 key{};
		GetActionAllBinding("use", key, sizeof(key));
		result["key"] = Platform::UTF8_to_CP1251(xr_string(key)).c_str();
	}
	return result;
}
