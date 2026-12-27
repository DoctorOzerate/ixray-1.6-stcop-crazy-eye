#pragma once
namespace KosterJournalHud
{
	bool Prepare();
	bool Prepared();
	bool Active();
	void Reset();
	float Play(const char* alias);
	void SetPage(int page,const char* text,int font);
	int PageLength(const char* text,int font);
	int TakeCommand();
	void Request(int value);
}
