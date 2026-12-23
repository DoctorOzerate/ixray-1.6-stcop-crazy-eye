#include "StdAfx.h"
#include "PdaContacts.h"

#include "Actor.h"
#include "Level.h"
#include "alife_registry_wrappers.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "../xrEngine/string_table.h"

extern CSE_ALifeTraderAbstract* ch_info_get_from_id(u16 id);

void PdaContactRecord::save(IWriter& stream)
{
	save_data(NpcId, stream);
	save_data(Known, stream);
	save_data(HasUnread, stream);
	save_data(UnreadCount, stream);
	save_data(KnownSince, stream);
	save_data(LastMessageTime, stream);
	save_data(DisplayName, stream);
}

void PdaContactRecord::load(IReader& stream)
{
	load_data(NpcId, stream);
	load_data(Known, stream);
	load_data(HasUnread, stream);
	load_data(UnreadCount, stream);
	load_data(KnownSince, stream);
	load_data(LastMessageTime, stream);
	load_data(DisplayName, stream);
}

void PdaContactMessage::save(IWriter& stream)
{
	save_data(Id, stream);
	save_data(ContactId, stream);
	save_data(Channel, stream);
	save_data(Author, stream);
	save_data(IsRead, stream);
	save_data(Replyable, stream);
	save_data(Time, stream);
	save_data(Text, stream);
}

void PdaContactMessage::load(IReader& stream)
{
	load_data(Id, stream);
	load_data(ContactId, stream);
	load_data(Channel, stream);
	load_data(Author, stream);
	load_data(IsRead, stream);
	load_data(Replyable, stream);
	load_data(Time, stream);
	load_data(Text, stream);
}

void PdaContactsData::save(IWriter& stream)
{
	save_data(Contacts, stream);
	save_data(Messages, stream);
	save_data(NextMessageId, stream);
}

void PdaContactsData::load(IReader& stream)
{
	load_data(Contacts, stream);
	load_data(Messages, stream);
	load_data(NextMessageId, stream);

	// Older builds logged captions concatenated with untranslated ids such as
	// "Новое задание: jup_b9_heli_1_crash_name". Repair such stored system texts.
	for (PdaContactMessage& message : Messages)
	{
		if (message.Author != static_cast<u8>(EPdaContactAuthor::System) || message.Text.size() == 0)
		{
			continue;
		}

		const xr_string source(message.Text.c_str());
		const shared_str whole = g_pStringTable->translate(source.c_str());
		if (whole != message.Text)
		{
			message.Text = whole.c_str();
			continue;
		}

		const size_t separator = source.rfind(": ");
		if (separator == xr_string::npos)
		{
			continue;
		}

		const xr_string suffix = source.substr(separator + 2);
		if (suffix.empty())
		{
			continue;
		}
		const shared_str translatedSuffix = g_pStringTable->translate(suffix.c_str());
		if (translatedSuffix.c_str() != suffix)
		{
			const xr_string repaired = source.substr(0, separator + 2) + translatedSuffix.c_str();
			message.Text = repaired.c_str();
		}
	}
}

namespace
{
	PdaContactRecord* FindContactRecord(PdaContactsData& data, u16 npcId)
	{
		for (PdaContactRecord& record : data.Contacts)
		{
			if (record.NpcId == npcId)
			{
				return &record;
			}
		}
		return nullptr;
	}
}

namespace PdaContacts
{
	PdaContactsData* GetData()
	{
		CActor* actor = Actor();
		if (!actor || !actor->contacts_registry)
		{
			return nullptr;
		}
		return &actor->contacts_registry->registry().objects();
	}

	PdaContactRecord* FindContact(u16 npcId)
	{
		PdaContactsData* data = GetData();
		return data ? FindContactRecord(*data, npcId) : nullptr;
	}

	PdaContactRecord& EnsureContact(u16 npcId)
	{
		PdaContactsData* data = GetData();
		VERIFY(data);
		if (PdaContactRecord* record = FindContactRecord(*data, npcId))
		{
			return *record;
		}

		PdaContactRecord record;
		record.NpcId = npcId;
		data->Contacts.push_back(record);
		return data->Contacts.back();
	}

	bool IsKnown(u16 npcId)
	{
		const PdaContactRecord* record = FindContact(npcId);
		return record != nullptr && record->Known;
	}

	bool AddKnown(u16 npcId)
	{
		PdaContactsData* data = GetData();
		if (!data || npcId == u16(-1))
		{
			return false;
		}

		PdaContactRecord& record = EnsureContact(npcId);
		record.Known = true;
		if (record.KnownSince == 0)
		{
			record.KnownSince = Level().GetGameTime();
		}

		if (CSE_ALifeTraderAbstract* info = ch_info_get_from_id(npcId))
		{
			record.DisplayName = info->m_character_name.c_str();
		}
		return true;
	}

	bool HasIncoming(u16 npcId)
	{
		const PdaContactsData* data = GetData();
		if (!data)
		{
			return false;
		}

		for (const PdaContactMessage& message : data->Messages)
		{
			if (message.Channel == static_cast<u8>(EPdaContactChannel::Direct)
				&& message.ContactId == npcId
				&& message.Author == static_cast<u8>(EPdaContactAuthor::Npc))
			{
				return true;
			}
		}
		return false;
	}

	PdaContactMessage* AddMessage(u16 contactId, EPdaContactChannel channel, EPdaContactAuthor author,
		const char* text, bool isRead, bool replyable)
	{
		PdaContactsData* data = GetData();
		if (!data)
		{
			return nullptr;
		}

		PdaContactMessage message;
		message.Id = data->NextMessageId++;
		message.ContactId = contactId;
		message.Channel = static_cast<u8>(channel);
		message.Author = static_cast<u8>(author);
		message.IsRead = isRead;
		message.Replyable = replyable;
		message.Time = Level().GetGameTime();
		message.Text = text ? text : "";
		data->Messages.push_back(message);

		if (PdaContactRecord* record = FindContactRecord(*data, contactId))
		{
			record->LastMessageTime = message.Time;
			if (!isRead)
			{
				record->HasUnread = true;
				++record->UnreadCount;
			}
		}
		return &data->Messages.back();
	}

	PdaContactMessage* FindMessage(u32 id)
	{
		PdaContactsData* data = GetData();
		if (!data)
		{
			return nullptr;
		}

		for (PdaContactMessage& message : data->Messages)
		{
			if (message.Id == id)
			{
				return &message;
			}
		}
		return nullptr;
	}

	const PdaContactMessage* FindLastDirect(u16 npcId)
	{
		const PdaContactsData* data = GetData();
		if (!data)
		{
			return nullptr;
		}

		for (auto it = data->Messages.rbegin(); it != data->Messages.rend(); ++it)
		{
			if (it->Channel == static_cast<u8>(EPdaContactChannel::Direct) && it->ContactId == npcId)
			{
				return &(*it);
			}
		}
		return nullptr;
	}

	bool SendNpcDirect(u16 npcId, const char* text)
	{
		if (!GetData() || npcId == u16(-1) || !text || !text[0])
		{
			return false;
		}

		EnsureContact(npcId);
		AddMessage(npcId, EPdaContactChannel::Direct, EPdaContactAuthor::Npc, text, false, false);
		return true;
	}

	bool SendActorDirect(u16 npcId, const char* text)
	{
		if (!IsKnown(npcId) || !text || !text[0])
		{
			return false;
		}

		AddMessage(npcId, EPdaContactChannel::Direct, EPdaContactAuthor::Actor, text, true, false);
		return true;
	}

	bool SendSystem(const char* text, bool duplicateToGeneral)
	{
		if (!GetData() || !text || !text[0])
		{
			return false;
		}

		// System and General feed share one merged tab: write one system-authored copy into General.
		(void)duplicateToGeneral;
		AddMessage(u16(-1), EPdaContactChannel::General, EPdaContactAuthor::System, text, true, false);
		return true;
	}

	bool SendGeneral(u16 authorNpcId, const char* text, bool replyable)
	{
		if (!GetData() || !text || !text[0])
		{
			return false;
		}

		const bool fromNpc = authorNpcId != u16(-1);
		if (fromNpc)
		{
			EnsureContact(authorNpcId);
		}

		AddMessage(authorNpcId, EPdaContactChannel::General,
			fromNpc ? EPdaContactAuthor::Npc : EPdaContactAuthor::System, text, true, replyable);
		return true;
	}

	void MarkDirectRead(u16 npcId)
	{
		PdaContactsData* data = GetData();
		if (!data)
		{
			return;
		}

		for (PdaContactMessage& message : data->Messages)
		{
			if (message.Channel == static_cast<u8>(EPdaContactChannel::Direct) && message.ContactId == npcId)
			{
				message.IsRead = true;
			}
		}

		if (PdaContactRecord* record = FindContactRecord(*data, npcId))
		{
			record->HasUnread = false;
			record->UnreadCount = 0;
		}
	}

	shared_str GetUnknownName()
	{
		return g_pStringTable ? g_pStringTable->translate("pda_contacts_unknown_name") : shared_str("Unknown");
	}

	shared_str GetSystemName()
	{
		return g_pStringTable ? g_pStringTable->translate("pda_contacts_system_name") : shared_str("System");
	}

	shared_str GetDisplayName(u16 npcId)
	{
		PdaContactRecord* record = FindContact(npcId);
		if (!record || !record->Known)
		{
			return GetUnknownName();
		}

		if (record->DisplayName.size())
		{
			return record->DisplayName;
		}

		if (CSE_ALifeTraderAbstract* info = ch_info_get_from_id(npcId))
		{
			record->DisplayName = info->m_character_name.c_str();
			return record->DisplayName;
		}

		return GetUnknownName();
	}
}
