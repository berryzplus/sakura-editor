/*! @file */
/*
	Copyright (C) 2008, kobake
	Copyright (C) 2018-2026, Sakura Editor Organization

	SPDX-License-Identifier: Zlib
*/
#ifndef SAKURA_CMAINSTATUSBAR_E2FC11D7_4513_4F96_BDCC_E9B278ED0718_H_
#define SAKURA_CMAINSTATUSBAR_E2FC11D7_4513_4F96_BDCC_E9B278ED0718_H_
#pragma once

#include "cxx/ResourceHolder.hpp"
#include "doc/CDocListener.h"
#include "env/CSakuraEnvironment.h"	//env::ShareDataClient
#include "window/CCustomizedWnd.hpp"

class CEditWnd;

/*!
 * @brief ステータスバー
 *
 * Windows標準のステータスバーをカスタマイズして使う。
 */
class CMainStatusBar final : public CCustomizedWnd, public env::ShareDataClient, public CDocListenerEx {
private:
	using FontHolder = cxx::ResourceHolder<&::DeleteObject, HFONT>;
	using MemDcHolder = cxx::ResourceHolder<&::DeleteDC>;
	using SelectionHolder = cxx::ResourceHolder<&::SelectObject>;

	using Base = CCustomizedWnd;
	using Me = CMainStatusBar;

public:
	static std::wstring UnicodeToHex(ECodeType eCodeType, std::wstring_view wide, const CommonSetting_Statusbar& sStatusbar);

	//作成・破棄
	explicit CMainStatusBar(CEditWnd* pOwner);

	void CreateStatusBar();		// ステータスバー作成
	void DestroyStatusBar();		/* ステータスバー破棄 */

	void SendStatusMessage2( const WCHAR* msg );	//	Jul. 9, 2005 genta メニューバー右端には出したくない長めのメッセージを出す

	/*!	SendStatusMessage2()が効き目があるかを予めチェック
		@date 2005.07.09 genta
		@note もしSendStatusMessage2()でステータスバー表示以外の処理を追加
		する場合にはここを変更しないと新しい場所への出力が行われない．
		
		@sa SendStatusMessage2
	*/
	bool SendStatusMessage2IsEffective() const
	{
		return nullptr != m_hwndStatusBar;
	}

	//取得
	LONG GetStatusBarHeight() const noexcept { return m_nStatusBarHeight; }
	HWND GetStatusHwnd() const noexcept { return m_hwndStatusBar; }
	HWND GetProgressHwnd() const noexcept { return m_hwndProgressBar; }

	//設定
	bool SetStatusText(int nIndex, int nOption, const WCHAR* pszText, size_t textLen = SIZE_MAX);
	void ShowProgressBar(bool bShow) const;

	void ShowCaretPosInfo(
		const POINT& ptCaret,
		std::wstring_view szCaretChar,
		std::wstring_view szCodeName,
		std::wstring_view szEolMode,
		bool bIsInsMode,
		double fZoomRatio,
		bool bClearStatus
	);

	void ShowCommandDescription(
		EFunctionCode eFuncCode
	);

	LRESULT DispatchEvent(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) override;

	void	OnDestroy(HWND hWnd) override;
	void	OnSize(HWND hWnd, UINT state, int cx, int cy);
	void	OnDrawItem(HWND hWnd, const DRAWITEMSTRUCT* pdis) const;
	LRESULT	OnNotify(HWND hWnd, int idFrom, NMHDR* pNMHDR);

private:
	CEditWnd*	m_pOwner;
	HWND		m_hwndStatusBar = nullptr;
	HWND		m_hwndProgressBar = nullptr;
	LONG		m_nStatusBarHeight = 0;
};

#endif /* SAKURA_CMAINSTATUSBAR_E2FC11D7_4513_4F96_BDCC_E9B278ED0718_H_ */
