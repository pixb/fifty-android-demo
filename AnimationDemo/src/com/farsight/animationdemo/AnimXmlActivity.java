package com.farsight.animationdemo;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.view.Menu;
import android.view.View;
import android.view.View.OnClickListener;
import android.view.animation.Animation;
import android.view.animation.AnimationUtils;
import android.widget.Button;
import android.widget.ImageView;

public class AnimXmlActivity extends Activity implements OnClickListener{
	Button btn_alpha;
	Button btn_scale;
	Button btn_translate;
	Button btn_rotate;
	ImageView iv;
	Animation anim;
	@Override
	protected void onCreate(Bundle savedInstanceState) {
		super.onCreate(savedInstanceState);
		setContentView(R.layout.activity_anim_demo);
		btn_alpha = (Button) findViewById(R.id.alpha);
		btn_scale = (Button) findViewById(R.id.scale);
		btn_translate = (Button) findViewById(R.id.translate);
		btn_rotate = (Button) findViewById(R.id.rotate);
		iv = (ImageView) findViewById(R.id.iv);
		btn_alpha.setOnClickListener(this);
		btn_scale.setOnClickListener(this);
		btn_translate.setOnClickListener(this);
		btn_rotate.setOnClickListener(this);
		iv.setOnClickListener(this);
	}

	@Override
	public boolean onCreateOptionsMenu(Menu menu) {
		// Inflate the menu; this adds items to the action bar if it is present.
		getMenuInflater().inflate(R.menu.activity_anim_demo, menu);
		return true;
	}

	@Override
	public void onClick(View v) {
		// TODO Auto-generated method stub
		switch(v.getId()){
		case R.id.alpha:
			anim = AnimationUtils.loadAnimation(this, R.anim.alpha);
			iv.startAnimation(anim);
			break;
		case R.id.scale:
			anim = AnimationUtils.loadAnimation(this, R.anim.scale);
			iv.startAnimation(anim);
			break;
		case R.id.translate:
//			int[] location = new int[2];
//            iv.getLocationOnScreen(location);
//            int x = location[0];
//            int y = location[1];
//            System.out.println("x:"+x+"y:"+y);
			anim = AnimationUtils.loadAnimation(this, R.anim.translate);
			iv.startAnimation(anim);
			break;
		case R.id.rotate:
			anim = AnimationUtils.loadAnimation(this, R.anim.rotate);
			iv.startAnimation(anim);
			break;
		case R.id.iv:
			Intent intent = new Intent(AnimXmlActivity.this,AnimCodeActivity.class);
			startActivity(intent);
			break;
		}
	}
}
