#pragma once

#include "alife_space.h"
#include "object_interfaces.h"

enum class EPdaContactChannel : u8
{
	Direct = 0,
	System = 1,
	General = 2
};

enum class EPdaContactAuthor : u8
{
	Actor = 0,
	Npc = 1,
	System = 2
};

struct PdaContactRecord final : public IPureSerializeObject<IReader, IWriter>
{
	u16			NpcId = u16(-1);
	bool		Known = false;
	bool		HasUnread = false;
	u32			UnreadCount = 0;
	ALife::_TIME_ID	KnownSince = 0;
	ALife::_TIME_ID	LastMessageTime = 0;
	shared_str	DisplayName;

	virtual void save(IWriter& stream) override;
	virtual void load(IReader& stream) override;
};

struct PdaContactMessage final : public IPureSerializeObject<IReader, IWriter>
{
	u32			Id = 0;
	u16			ContactId = u16(-1);
	u8			Channel = 0;
	u8			Author = 0;
	bool		IsRead = true;
	bool		Replyable = false;
	ALife::_TIME_ID	Time = 0;
	shared_str	Text;

	virtual void save(IWriter& stream) override;
	virtual void load(IReader& stream) override;
};

struct PdaContactsData final : public IPureSerializeObject<IReader, IWriter>
{
	xr_vector<PdaContactRecord>	Contacts;
	xr_vector<PdaContactMessage>	Messages;
	u32			NextMessageId = 1;

	virtual void save(IWriter& stream) override;
	virtual void load(IReader& stream) override;
};

namespace PdaContacts
{
	PdaContactsData*	GetData();
	PdaContactRecord*	FindContact(u16 npcId);
	PdaContactRecord&	EnsureContact(u16 npcId);
	bool				IsKnown(u16 npcId);
	bool				AddKnown(u16 npcId);
	bool				HasIncoming(u16 npcId);
	PdaContactMessage*	AddMessage(u16 contactId, EPdaContactChannel channel, EPdaContactAuthor author,
							const char* text, bool isRead, bool replyable);
	PdaContactMessage*	FindMessage(u32 id);
	const PdaContactMessage* FindLastDirect(u16 npcId);
	bool				SendNpcDirect(u16 npcId, const char* text);
	bool				SendActorDirect(u16 npcId, const char* text);
	bool				SendSystem(const char* text, bool duplicateToGeneral);
	bool				SendGeneral(u16 authorNpcId, const char* text, bool replyable);
	void				MarkDirectRead(u16 npcId);
	shared_str			GetDisplayName(u16 npcId);
	shared_str			GetUnknownName();
	shared_str			GetSystemName();
}
