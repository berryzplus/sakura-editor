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
#include "util/window.h"
#include "window/CCustomizedWnd.hpp"

class CEditWnd;

/*!
 * @brief メインツールバー
 */
class CMainToolBar final : public CCustomizedWnd, public TSingleInstance<CMainToolBar> {
private:
	using FontHolder = cxx::ResourceHolder<&::DeleteObject, HFONT>;
	using MemDcHolder = cxx::ResourceHolder<&::DeleteDC>;
	using SelectionHolder = cxx::ResourceHolder<&::SelectObject>;

	using SGetTextResult = apiwrap::SGetTextResult;

	using Base = CCustomizedWnd;
	using Me = CMainToolBar;

public:
	struct SearchBox final : public CCustomizedWnd {
		static LRESULT CALLBACK GetMsgProc(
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

		HWND GetHwnd() const noexcept { return m_hWnd; }

		void	OnDestroy(HWND hWnd) override;

		void	ProcSearchBox(UINT vk, int cRepeat, UINT flags) const;

		CMainToolBar& m_This;

		HWND m_hWnd = nullptr;
		HHOOK m_hHook = nullptr;
		FontHolder m_hFont = nullptr;
		CRecentSearch m_cRecentSearch{};
	};

	explicit CMainToolBar(CEditWnd* pOwner);

	//作成・破棄
	void CreateToolBar( void );		//!< ツールバー作成
	void DestroyToolBar( void );	//!< ツールバー破棄

	//イベント
	void OnToolbarTimer( void );	//!< タイマーの処理 20060128 aroka
	void UpdateToolbar( void );		//!< ツールバーの表示を更新する		// 2008.09.23 nasukoji

	//共有データとの同期
	void AcceptSharedSearchKey();

	//取得
	HWND GetToolbarHwnd() const{ return m_hwndToolBar; }
	HWND GetRebarHwnd() const{ return m_hwndReBar; }

	HWND	GetSearchHwnd() const noexcept { return m_SearchBox.GetHwnd(); }

	SGetTextResult	GetSearchKey() const;

	bool	UpdateSearchKey() const;

	//操作
	void SetFocusSearchBox( void ) const;		/* ツールバー検索ボックスへフォーカスを移動 */	// 2006.06.04 yukihane

	LRESULT DispatchEvent(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) override;

	void	OnDestroy(HWND hWnd) override;

	// テスト用
	auto& GetSearchBox() noexcept { return m_SearchBox; }

private:
	CEditWnd*	m_pOwner;
	HWND		m_hwndToolBar = nullptr;

	//子ウィンドウ
	HWND		m_hwndReBar = nullptr;		//!< Rebar ウィンドウ	//@@@ 2006.06.17 ryoji

	SearchBox	m_SearchBox{ *this };

	HIMAGELIST				m_hImageList = nullptr;
	HIMAGELIST				m_hDisabledImageList = nullptr;
};

#endif /* SAKURA_CMAINTOOLBAR_FEA7E388_DFEC_4E15_94CC_90A7E779797B_H_ */
