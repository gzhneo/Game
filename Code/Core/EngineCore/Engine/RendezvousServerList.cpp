/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

#include "Engine/RendezvousServerList.h"

#include "Engine/NetAddress.h"
#include "Engine/Rendezvous.h"

#include <algorithm>
#include <charconv>

namespace Engine
{

namespace
{
	std::string_view trimmed(std::string_view line)
	{
		const std::size_t hash = line.find('#');
		if (hash != std::string_view::npos)
			line = line.substr(0, hash);
		const auto blank = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
		while (!line.empty() && blank(line.front()))
			line.remove_prefix(1);
		while (!line.empty() && blank(line.back()))
			line.remove_suffix(1);
		return line;
	}

	template <typename Visit>
	void forEachLine(std::string_view text, Visit visit)
	{
		while (!text.empty())
		{
			const std::size_t end = text.find('\n');
			visit(trimmed(text.substr(0, end)));
			if (end == std::string_view::npos)
				break;
			text.remove_prefix(end + 1);
		}
	}

	struct FoundServer
	{
		std::string text;
		long day = 0;
	};

	constexpr std::string_view SEEN = "# seen ";

	// Entries that have not expired; one without a readable day counts as named today.
	std::vector<FoundServer> readFound(std::string_view text, long today)
	{
		std::vector<FoundServer> found;
		while (!text.empty())
		{
			const std::size_t end = text.find('\n');
			const std::string_view line = text.substr(0, end);
			text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
			const std::string_view server = trimmed(line);
			if (!RendezvousServerList::isServerText(server)
				|| std::any_of(found.begin(), found.end(), [server](const FoundServer &f) { return f.text == server; }))
			{
				continue;
			}
			FoundServer entry{ std::string(server), today };
			const std::size_t seen = line.find(SEEN);
			if (seen != std::string_view::npos)
			{
				long day = 0;
				const char *first = line.data() + seen + SEEN.size();
				if (std::from_chars(first, line.data() + line.size(), day).ec == std::errc() && day >= 0 && day <= today)
					entry.day = day;
			}
			if (today - entry.day <= RendezvousServerList::FOUND_DAYS)
				found.push_back(std::move(entry));
		}
		return found;
	}
}

bool RendezvousServerList::isServerText(std::string_view text)
{
	return !text.empty() && text.size() <= TREFF_MAX_SERVER_TEXT
		&& parseNetTarget(text).kind != NetTarget::Kind::Invalid;
}

bool RendezvousServerList::contains(std::string_view text) const
{
	return std::find(m_servers.begin(), m_servers.end(), text) != m_servers.end();
}

bool RendezvousServerList::remove(std::string_view text)
{
	const auto it = std::find(m_servers.begin(), m_servers.end(), text);
	if (it == m_servers.end())
		return false;
	m_servers.erase(it);
	return true;
}

bool RendezvousServerList::add(std::string_view text)
{
	if (!isServerText(text) || contains(text) || m_servers.size() >= MAX_SERVERS)
		return false;
	m_servers.emplace_back(text);
	return true;
}

void RendezvousServerList::addLines(std::string_view fileText)
{
	forEachLine(fileText, [this](std::string_view line) { add(line); });
}

std::vector<std::string> RendezvousServerList::addFound(const std::vector<std::string> &named)
{
	std::vector<std::string> added;
	for (const std::string &text : named)
	{
		if (add(text))
			added.push_back(text);
	}
	return added;
}

std::string RendezvousServerList::foundFile(std::string_view oldText, const std::vector<std::string> &added,
	const std::vector<std::string> &named, long today)
{
	std::vector<FoundServer> found = readFound(oldText, today);
	for (FoundServer &entry : found)
	{
		if (std::find(named.begin(), named.end(), entry.text) != named.end())
			entry.day = today;
	}
	for (const std::string &text : added)
	{
		if (isServerText(text)
			&& std::none_of(found.begin(), found.end(), [&text](const FoundServer &f) { return f.text == text; }))
		{
			found.push_back({ text, today });
		}
	}
	if (found.size() > MAX_FOUND)
		found.erase(found.begin(), found.end() - static_cast<std::ptrdiff_t>(MAX_FOUND));
	std::string out = "# rendezvous servers named by other servers\n";
	for (const FoundServer &entry : found)
		out += entry.text + " " + std::string(SEEN) + std::to_string(entry.day) + "\n";
	return out;
}

std::string RendezvousServerList::currentFound(std::string_view fileText, long today)
{
	std::string out;
	for (const FoundServer &entry : readFound(fileText, today))
		out += entry.text + "\n";
	return out;
}

std::string RendezvousServerList::withServer(std::string_view fileText, std::string_view server)
{
	bool listed = false;
	forEachLine(fileText, [&](std::string_view line) { listed = listed || line == server; });
	std::string out(fileText);
	if (listed)
		return out;
	if (!out.empty() && out.back() != '\n')
		out += '\n';
	out.append(server);
	out += '\n';
	return out;
}

std::string RendezvousServerList::withoutServer(std::string_view fileText, std::string_view server)
{
	std::string out;
	while (!fileText.empty())
	{
		const std::size_t end = fileText.find('\n');
		const std::string_view line = fileText.substr(0, end);
		if (trimmed(line) != server)
		{
			out.append(line);
			if (end != std::string_view::npos)
				out += '\n';
		}
		if (end == std::string_view::npos)
			break;
		fileText.remove_prefix(end + 1);
	}
	return out;
}

} // namespace Engine
