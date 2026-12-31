/*! @file */
/*
	Copyright (C) 2008, kobake
	Copyright (C) 2018-2026, Sakura Editor Organization

	SPDX-License-Identifier: Zlib
*/
#ifndef SAKURA_CMAINTOOLBAR_FEA7E388_DFEC_4E15_94CC_90A7E779797B_H_
#define SAKURA_CMAINTOOLBAR_FEA7E388_DFEC_4E15_94CC_90A7E779797B_H_
#pragma once

#include "cxx/ResourceHolder.hpp"
#include "recent/CRecentSearch.h"
#include "util/design_template.h"
#include "util/window.h"
#include "window/CCustomizedWnd.hpp"

class CEditWnd;

/*!
 * @brief メインツールバー
 *
 * Windows標準のツールバーをカスタマイズして使う。
 */
class CMainToolBar final : public CCustomizedWnd, public TSingleInstance<CMainToolBar> {
private:
	using FontHolder = cxx::ResourceHolder<&::DeleteObject, HFONT>;
	using MemDcHolder = cxx::ResourceHolder<&::DeleteDC>;
	using MenuHolder = cxx::ResourceHolder<&::DestroyMenu>;
	using SelectionHolder = cxx::ResourceHolder<&::SelectObject>;

	using SGetTextResult = apiwrap::SGetTextResult;

	using Base = CCustomizedWnd;
	using Me = CMainToolBar;

public:
	//! 検索ボックス（標準コンボボックスをカスタマイズして使う。）
	struct SearchBox final : public CCustomizedWnd {
		static LRESULT CALLBACK EatMessage(
			int nCode,
			WPARAM wParam,
			LPARAM lParam
		);

		using Base = CCustomizedWnd;

		explicit SearchBox(CMainToolBar& This_)
			: m_This(This_)
		{
		}

		bool AttachWnd(
			HWND hWnd
		) override;

		HWND	GetHwnd() const noexcept { return m_hWnd; }

		void	OnDestroy(HWND hWnd) override;

		SGetTextResult	GetSearchKey() const;

		void	ProcSearchBox(UINT vk, int cRepeat, UINT flags) const;

		CMainToolBar& m_This;

		HWND m_hWnd = nullptr;
		HHOOK m_hHook = nullptr;
		FontHolder m_hFont = nullptr;
		CRecentSearch m_cRecentSearch{};
	};

	explicit CMainToolBar(CEditWnd* pOwner);

	//作成・破棄
	void	CreateToolBar();	//!< ツールバー作成
	void	DestroyToolBar();	//!< ツールバー破棄

	//イベント
	void	OnToolbarTimer();		//!< タイマーの処理 20060128 aroka
	void	UpdateToolbar();		//!< ツールバーの表示を更新する		// 2008.09.23 nasukoji

	//共有データとの同期
	void	AcceptSharedSearchKey() const;

	//取得
	HWND	GetRebarHwnd() const noexcept { return m_hwndReBar; }
	HWND	GetSearchHwnd() const noexcept { return m_SearchBox.GetHwnd(); }
	HWND	GetToolbarHwnd() const noexcept { return m_hwndToolBar; }

	SGetTextResult	GetSearchKey() const;

	void GetTooltipText(
		UINT_PTR idFrom,
		std::span<WCHAR> buffer
	) const;

	//操作
	void	SetFocusSearchBox() const;

	int TrackFileDropDownMenu(
		UINT uFlags,
		LONG x,
		LONG y
	) const;

	bool	UpdateSearchKey() const;

	LRESULT DispatchEvent(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) override;

	void	OnDestroy(HWND hWnd) override;

	// テスト用
	auto& GetSearchBox() noexcept { return m_SearchBox; }

private:
	CEditWnd*	m_pOwner;
	HWND		m_hwndToolBar = nullptr;

	//子ウィンドウ
	HWND		m_hwndReBar = nullptr;		//!< Rebar ウィンドウ	//@@@ 2006.06.17 ryoji

	std::wstring	m_ToolTipText{};

	SearchBox		m_SearchBox{ *this };

	HIMAGELIST				m_hImageList = nullptr;
	HIMAGELIST				m_hDisabledImageList = nullptr;
};

#endif /* SAKURA_CMAINTOOLBAR_FEA7E388_DFEC_4E15_94CC_90A7E779797B_H_ */
